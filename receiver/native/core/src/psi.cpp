#include "m14/psi.hpp"

#include <algorithm>
#include <array>
#include <sstream>

namespace m14 {

namespace {
const std::array<uint32_t, 256>& crcTable() {
  static const std::array<uint32_t, 256> t = [] {
    std::array<uint32_t, 256> a{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i << 24;
      for (int k = 0; k < 8; ++k)
        c = (c & 0x80000000u) ? (c << 1) ^ 0x04C11DB7u : (c << 1);
      a[i] = c;
    }
    return a;
  }();
  return t;
}
constexpr size_t kTs = 188;
constexpr uint16_t kPatPid = 0;
}  // namespace

uint32_t mpegCrc32(const uint8_t* d, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  const auto& t = crcTable();
  for (size_t i = 0; i < n; ++i) c = (c << 8) ^ t[((c >> 24) ^ d[i]) & 0xFF];
  return c;
}

std::string PsiResult::toJson() const {
  std::ostringstream o;
  o << "{\"generation\":" << generation << ",\"requestId\":\"" << requestId << "\",\"service\":\"" << service
    << "\",\"quality\":\"" << quality << "\",\"patVersion\":" << int(patVersion)
    << ",\"pmtVersion\":" << int(pmtVersion) << ",\"programs\":[";
  for (size_t i = 0; i < programs.size(); ++i)
    o << (i ? "," : "") << "{\"program\":" << programs[i].first
      << ",\"pmtPid\":" << programs[i].second << "}";
  o << "],\"selectedProgram\":" << selectedProgram << ",\"pcrPid\":" << pcrPid
    << ",\"streams\":[";
  for (size_t i = 0; i < streams.size(); ++i)
    o << (i ? "," : "") << "{\"pid\":" << streams[i].pid
      << ",\"streamType\":" << int(streams[i].streamType) << "}";
  o << "],\"status\":\"valid\"}";
  return o.str();
}

PsiAssembler::PsiAssembler(uint64_t g, size_t maxPartial)
    : generation_(g), maxPartial_(maxPartial) {}

void PsiAssembler::reset(uint64_t g) {
  generation_ = g;
  residual_.clear();
  pids_.clear();
  stats_ = PsiStats{};
  havePat_ = havePmt_ = false;
  patPrograms_.clear();
  patNetwork_.reset();
  selectedProgram_ = pmtPid_ = pcrPid_ = 0;
  es_.clear();
  patSet_ = PatSet{};
  result_.reset();
}

void PsiAssembler::setContext(std::string r, std::string s, std::string q) { reqId_ = std::move(r); svc_ = std::move(s); qual_ = std::move(q); }

void PsiAssembler::signalDiscontinuity() {
  ++stats_.overflowResets;
  residual_.clear();
  for (auto& kv : pids_) {
    kv.second.buf.clear();
    kv.second.active = false;
    kv.second.lastCc = -1;
  }
}

void PsiAssembler::feed(const uint8_t* data, size_t len) {
  std::vector<uint8_t> joined;
  const uint8_t* p = data;
  size_t n = len;
  if (!residual_.empty()) {
    joined = residual_;
    joined.insert(joined.end(), data, data + len);
    residual_.clear();
    p = joined.data();
    n = joined.size();
  }
  size_t i = 0;
  while (i < n) {
    if (p[i] != 0x47) {  // resync: require next sync byte one packet later when possible
      ++stats_.syncLoss;
      ++i;
      continue;
    }
    if (n - i < kTs) {
      residual_.assign(p + i, p + n);
      return;
    }
    if (n - i >= kTs + 1 && p[i + kTs] != 0x47) {  // false sync
      ++stats_.syncLoss;
      ++i;
      continue;
    }
    handlePacket(p + i);
    i += kTs;
  }
}

void PsiAssembler::handlePacket(const uint8_t* p) {
  ++stats_.packets;
  const bool tei = p[1] & 0x80;
  const bool pusi = p[1] & 0x40;
  const uint16_t pid = ((p[1] & 0x1F) << 8) | p[2];
  const int afc = (p[3] >> 4) & 3;
  const int cc = p[3] & 0x0F;
  if (pid != kPatPid && (!havePat_ || (pid != pmtPid_))) {
    // Before PAT is known only PID 0 matters; after, only the selected PMT PID.
    return;
  }
  if (tei) {
    ++stats_.tei;
    auto& st = pids_[pid];
    st.buf.clear();
    st.active = false;
    st.lastCc = -1;
    return;
  }
  if (afc == 0 || afc == 2) return;  // reserved / no payload
  size_t off = 4;
  if (afc == 3) {
    size_t alen = p[4];
    off = 5 + alen;
    if (off > kTs) {  // adaptation field overruns packet
      ++stats_.invalidSections;
      auto& st = pids_[pid];
      st.buf.clear();
      st.active = false;
      return;
    }
  }
  auto& st = pids_[pid];
  if (afc == 3 && p[4] > 0 && (p[5] & 0x80)) { st.lastCc = -1; st.buf.clear(); st.active = false; }  // discontinuity_indicator
  if (st.lastCc >= 0) {
    if (cc == st.lastCc) {  // duplicate packet (one repetition allowed)
      ++stats_.duplicates;
      return;
    }
    if (cc != ((st.lastCc + 1) & 0x0F)) {
      ++stats_.continuityErrors;
      st.buf.clear();
      st.active = false;
    }
  }
  st.lastCc = cc;
  handlePayload(pid, pusi, p + off, kTs - off);
}

void PsiAssembler::handlePayload(uint16_t pid, bool pusi, const uint8_t* d,
                                 size_t n) {
  auto& st = pids_[pid];
  if (n == 0) return;
  if (pusi) {
    size_t ptr = d[0];
    if (1 + ptr > n) {  // pointer_field out of bounds
      ++stats_.invalidSections;
      st.buf.clear();
      st.active = false;
      return;
    }
    // Tail of the previous section.
    if (st.active && ptr > 0) {
      appendAndExtract(pid, st, d + 1, ptr);
    }
    // Anything left of previous section is incomplete/invalid now.
    st.buf.clear();
    st.active = false;
    appendAndExtract(pid, st, d + 1 + ptr, n - 1 - ptr);
  } else {
    if (!st.active) return;  // no section start seen: ignore
    appendAndExtract(pid, st, d, n);
  }
}

// Append bytes to the section buffer and emit every complete section; a 0xFF
// byte at a section boundary means stuffing for the rest of the packet.
void PsiAssembler::appendAndExtract(uint16_t pid, PidState& st,
                                    const uint8_t* d, size_t n) {
  size_t i = 0;
  while (i < n) {
    if (!st.active) {
      if (d[i] == 0xFF) return;  // stuffing
      st.active = true;
      st.buf.clear();
    }
    // Need header (3 bytes) to know length.
    while (st.buf.size() < 3 && i < n) st.buf.push_back(d[i++]);
    if (st.buf.size() < 3) return;
    const size_t secLen = ((st.buf[1] & 0x0F) << 8) | st.buf[2];
    const size_t total = 3 + secLen;
    if (secLen > 1021 || total > maxPartial_) {
      ++stats_.invalidSections;
      if (total > maxPartial_) ++stats_.overflowResets;
      st.buf.clear();
      st.active = false;
      return;
    }
    size_t need = total - st.buf.size();
    size_t take = std::min(need, n - i);
    st.buf.insert(st.buf.end(), d + i, d + i + take);
    i += take;
    if (st.buf.size() < total) return;  // wait for next packet
    onSection(pid, st.buf.data(), st.buf.size());
    st.buf.clear();
    st.active = false;
  }
}

void PsiAssembler::onSection(uint16_t pid, const uint8_t* s, size_t len) {
  if (len < 12 || !(s[1] & 0x80)) {  // need long form with syntax indicator
    ++stats_.invalidSections;
    return;
  }
  if (mpegCrc32(s, len) != 0) {  // CRC over whole section incl. CRC_32 == 0
    ++stats_.crcErrors;
    return;
  }
  const bool curNext = s[5] & 0x01;
  if (!curNext) return;  // next-table, not applicable yet
  if (pid == kPatPid && s[0] == 0x00) onPat(s, len);
  else if (havePat_ && pid == pmtPid_ && s[0] == 0x02) onPmt(s, len);
  else ++stats_.invalidSections;
}

void PsiAssembler::onPat(const uint8_t* s, size_t len) {
  const uint8_t ver = (s[5] >> 1) & 0x1F;
  const uint8_t secNum = s[6], last = s[7];
  if (secNum > last) { ++stats_.invalidSections; return; }
  const size_t body = len - 4;  // exclude CRC
  if ((body - 8) % 4 != 0) { ++stats_.invalidSections; return; }
  std::vector<std::pair<uint16_t, uint16_t>> progs;
  std::optional<uint16_t> net;
  for (size_t i = 8; i + 4 <= body; i += 4) {
    uint16_t prog = (s[i] << 8) | s[i + 1];
    uint16_t pid = ((s[i + 2] & 0x1F) << 8) | s[i + 3];
    if (prog == 0) net = pid; else progs.emplace_back(prog, pid);
  }
  ++stats_.sectionsAccepted;
  // Section set for this version: a new version or section count restarts assembly.
  if (!patSet_.active || patSet_.version != ver || patSet_.last != last) { patSet_ = PatSet{}; patSet_.active = true; patSet_.version = ver; patSet_.last = last; }
  patSet_.parts[secNum] = progs;
  patSet_.net[secNum] = net;
  if (patSet_.parts.size() != size_t(last) + 1) return;  // wait for the remaining sections
  std::vector<std::pair<uint16_t, uint16_t>> all; std::optional<uint16_t> allNet;
  for (auto& kv : patSet_.parts) all.insert(all.end(), kv.second.begin(), kv.second.end());
  for (auto& kv : patSet_.net) if (kv.second) allNet = kv.second;
  if (all.empty()) { ++stats_.invalidSections; return; }
  if (havePat_ && ver == patVersion_ && all == patPrograms_) return;  // repeat of the current table
  // New or changed PAT: reacquire PMT (FR-10.05).
  havePat_ = true;
  patVersion_ = ver;
  patPrograms_ = all;
  patNetwork_ = allNet;
  auto sel = std::min_element(all.begin(), all.end());
  selectedProgram_ = sel->first;
  pmtPid_ = sel->second;
  havePmt_ = false;
  result_.reset();
  pids_.erase(pmtPid_);
}

void PsiAssembler::onPmt(const uint8_t* s, size_t len) {
  const uint16_t prog = (s[3] << 8) | s[4];
  if (prog != selectedProgram_) {
    ++stats_.invalidSections;
    return;
  }
  if (s[6] != 0 || s[7] != 0) {
    ++stats_.invalidSections;
    return;
  }
  const uint8_t ver = (s[5] >> 1) & 0x1F;
  const size_t body = len - 4;
  if (body < 12) {
    ++stats_.invalidSections;
    return;
  }
  const uint16_t pcr = ((s[8] & 0x1F) << 8) | s[9];
  const size_t piLen = ((s[10] & 0x0F) << 8) | s[11];
  size_t i = 12 + piLen;
  if (i > body) {
    ++stats_.invalidSections;
    return;
  }
  std::vector<EsInfo> es;
  while (i < body) {
    if (i + 5 > body) {
      ++stats_.invalidSections;
      return;
    }
    EsInfo e;
    e.streamType = s[i];
    e.pid = ((s[i + 1] & 0x1F) << 8) | s[i + 2];
    const size_t esLen = ((s[i + 3] & 0x0F) << 8) | s[i + 4];
    i += 5;
    if (i + esLen > body) {
      ++stats_.invalidSections;
      return;
    }
    i += esLen;
    es.push_back(e);
  }
  ++stats_.sectionsAccepted;
  havePmt_ = true;
  pmtVersion_ = ver;
  pcrPid_ = pcr;
  es_ = std::move(es);
  maybePublish();
}

void PsiAssembler::maybePublish() {
  if (!havePat_ || !havePmt_) return;
  PsiResult r;
  r.generation = generation_;
  r.requestId = reqId_; r.service = svc_; r.quality = qual_;
  r.programs = patPrograms_;
  r.networkPid = patNetwork_;
  r.selectedProgram = selectedProgram_;
  r.pcrPid = pcrPid_;
  r.streams = es_;
  r.patVersion = patVersion_;
  r.pmtVersion = pmtVersion_;
  result_ = std::move(r);
}

}  // namespace m14
