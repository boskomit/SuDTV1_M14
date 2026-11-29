// TC-U03/U04: independently constructed PSI fixtures (bitwise CRC oracle).
#include <cstring>
#include <vector>
#include "check.hpp"
#include "psi_fixtures.hpp"
#include "m14/psi.hpp"
using namespace m14;
using namespace fx;
int main() {
  // Known stream: program 1 -> PMT 0x100, PCR 0x101, H.264(0x1B) 0x101, AAC(0x0F) 0x102.
  int ccPat = 0, ccPmt = 0;
  Bytes ts;
  app(ts, packetize(0, pat({{0, 0x10}, {1, 0x100}}), ccPat));
  app(ts, packetize(0x100, pmt(1, 0x101, {{0x1B, 0x101}, {0x0F, 0x102}}, 0, 6), ccPmt));
  {  // complete, fed in odd chunk sizes
    PsiAssembler a(7);
    for (size_t i = 0; i < ts.size(); i += 61) a.feed(&ts[i], std::min<size_t>(61, ts.size() - i));
    CHECK(a.result().has_value());
    auto& r = *a.result();
    CHECK(r.generation == 7 && r.selectedProgram == 1 && r.pcrPid == 0x101);
    CHECK(r.programs.size() == 1 && r.programs[0].first == 1 && r.programs[0].second == 0x100);
    CHECK(r.networkPid && *r.networkPid == 0x10);  // program 0 not a PMT mapping
    CHECK(r.streams.size() == 2 && r.streams[0] == EsInfo{0x1B, 0x101} && r.streams[1] == EsInfo{0x0F, 0x102});
  }
  {  // PMT fragmented across packets (large ES list), multiple PAT entries
    std::vector<std::pair<int, int>> many;
    for (int i = 0; i < 40; ++i) many.push_back({0x1B, 0x200 + i});
    int c1 = 0, c2 = 0; Bytes t;
    app(t, packetize(0, pat({{3, 0x300}, {2, 0x200}}), c1));  // lowest program (2) selected
    app(t, packetize(0x200, pmt(2, 0x200, many), c2));
    PsiAssembler a; a.feed(t.data(), t.size());
    CHECK(a.result() && a.result()->programs.size() == 2 && a.result()->selectedProgram == 2);
    CHECK(a.result() && a.result()->streams.size() == 40);
  }
  {  // two sections in one packet with nonzero pointer (tail of previous + new)
    Bytes s1 = pat({{1, 0x100}}), s2 = pat({{1, 0x100}}, 1);
    // packet 1: start of s1 only partially
    Bytes whole = s1; app(whole, s2);
    Bytes pk(188, 0xFF); pk[0]=0x47; pk[1]=0x40; pk[2]=0; pk[3]=0x10; pk[4]=0;
    std::memcpy(&pk[5], whole.data(), whole.size());
    PsiAssembler a; a.feed(pk.data(), pk.size());
    CHECK(a.stats().sectionsAccepted == 2);  // both sections in one packet
    CHECK(a.result() == std::nullopt);       // PAT only: PMT missing -> incomplete
  }
  // --- U04: malformed ---
  {  // CRC error
    Bytes t = ts; t[188 * 0 + 5 + 8] ^= 0x01;  // flip a PAT body byte
    PsiAssembler a; a.feed(t.data(), t.size());
    CHECK(a.stats().crcErrors >= 1 && !a.result());
    // valid repetition (continuing continuity counters) recovers
    Bytes rep; int p2 = ccPat, m2 = ccPmt;
    app(rep, packetize(0, pat({{0, 0x10}, {1, 0x100}}), p2));
    app(rep, packetize(0x100, pmt(1, 0x101, {{0x1B, 0x101}, {0x0F, 0x102}}, 0, 6), m2));
    a.feed(rep.data(), rep.size());
    CHECK(a.result().has_value());
  }
  {  // TEI
    Bytes t = ts; t[1] |= 0x80;
    PsiAssembler a; a.feed(t.data(), t.size());
    CHECK(a.stats().tei == 1 && !a.result());
  }
  {  // truncated stream: only PAT, last packet cut
    PsiAssembler a; a.feed(ts.data(), 100);
    CHECK(!a.result());
  }
  {  // invalid section_length (over bound) and pointer out of range
    Bytes pk(188, 0xFF); pk[0]=0x47; pk[1]=0x40; pk[2]=0; pk[3]=0x10; pk[4]=0;
    pk[5]=0x00; pk[6]=0xBF; pk[7]=0xFF;
    PsiAssembler a; a.feed(pk.data(), pk.size());
    CHECK(!a.result() && a.stats().invalidSections == 1);
    Bytes q(188, 0xFF); q[0]=0x47; q[1]=0x40; q[2]=0; q[3]=0x11; q[4]=200;  // pointer > payload
    a.feed(q.data(), q.size());
    CHECK(!a.result() && a.stats().invalidSections == 2);
  }
  {  // duplicate packet ignored; missing continuity drops partial section
    Bytes t = ts; PsiAssembler a;
    a.feed(t.data(), 188); a.feed(t.data(), 188);
    CHECK(a.stats().duplicates == 1);
  }
  {  // continuity gap in fragmented PMT must not yield a result
    std::vector<std::pair<int, int>> many;
    for (int i = 0; i < 100; ++i) many.push_back({0x1B, 0x200 + i});
    int c1 = 0, c2 = 0; Bytes pt = packetize(0, pat({{1, 0x200}}), c1);
    Bytes pm = packetize(0x200, pmt(1, 0x200, many), c2);
    PsiAssembler a; a.feed(pt.data(), pt.size());
    a.feed(pm.data(), 188);                 // packet 0
    a.feed(pm.data() + 376, pm.size() - 376);  // skip packet 1
    CHECK(!a.result() && a.stats().continuityErrors >= 1);
  }
  {  // sync loss: garbage prefix then valid stream
    Bytes t(37, 0x55); app(t, ts);
    PsiAssembler a; a.feed(t.data(), t.size());
    CHECK(a.result().has_value() && a.stats().syncLoss >= 37);
  }
  {  // generation reset purges everything; version change reacquires
    PsiAssembler a(1); a.feed(ts.data(), ts.size());
    CHECK(a.result());
    a.reset(2);
    CHECK(!a.result() && a.generation() == 2);
    int c1 = 0, c2 = 0; Bytes t;
    app(t, packetize(0, pat({{1, 0x100}}, 1), c1));
    app(t, packetize(0x100, pmt(1, 0x101, {{0x1B, 0x101}}, 1), c2));
    a.feed(t.data(), t.size());
    CHECK(a.result() && a.result()->generation == 2 && a.result()->patVersion == 1);
    // PAT with new version & different PMT PID triggers reacquire (result cleared)
    int c3 = c1; Bytes u = packetize(0, pat({{1, 0x150}}, 2), c3);
    a.feed(u.data(), u.size());
    CHECK(!a.result());
  }
  {  // overflow signal drops partial state
    PsiAssembler a; a.feed(ts.data(), 188 * 1); a.signalDiscontinuity();
    CHECK(a.stats().overflowResets == 1);
  }
  {  // CRC oracle self-check (known value: PAT {1->0x100} section CRC verified bitwise)
    Bytes s = pat({{1, 0x100}});
    CHECK(mpegCrc32(s.data(), s.size()) == 0);
  }
  {  // multi-section PAT: two sections (section_number/last_section_number), both required, version change restarts
    auto sec = [&](uint8_t secNum, uint8_t last, const std::vector<std::pair<int, int>>& e, uint8_t ver) {
      Bytes b; for (auto& p : e) { b.push_back(p.first >> 8); b.push_back(p.first); b.push_back(0xE0 | (p.second >> 8)); b.push_back(p.second); }
      Bytes s{0x00, 0, 0, 0, 1, uint8_t(0xC0 | (ver << 1) | 1), secNum, last};
      s.insert(s.end(), b.begin(), b.end());
      size_t len = s.size() - 3 + 4; s[1] = 0xB0 | ((len >> 8) & 0x0F); s[2] = len & 0xFF;
      uint32_t c = crcBitwise(s); for (int i = 3; i >= 0; --i) s.push_back(c >> (8 * i));
      return s; };
    int c0 = 0, c1 = 0; Bytes t;
    app(t, packetize(0, sec(1, 1, {{2, 0x200}}, 3), c0));            // second section first
    PsiAssembler a; a.feed(t.data(), t.size());
    int pm = 0; Bytes tp = packetize(0x100, pmt(1, 0x101, {{0x1B, 0x101}}), pm);
    a.feed(tp.data(), tp.size());
    CHECK(!a.result());                                              // PAT incomplete: nothing published
    Bytes t2 = packetize(0, sec(0, 1, {{1, 0x100}}, 3), c0);
    a.feed(t2.data(), t2.size());
    int pm2 = pm; Bytes tp2 = packetize(0x100, pmt(1, 0x101, {{0x1B, 0x101}}), pm2);
    a.feed(tp2.data(), tp2.size());
    CHECK(a.result() && a.result()->programs.size() == 2 && a.result()->selectedProgram == 1);
    (void)c1;
  }
  {  // discontinuity_indicator allows a continuity jump without false error; context in JSON
    int cc = 0; Bytes t = packetize(0, pat({{1, 0x100}}), cc);
    PsiAssembler a; a.setContext("req-1", "svc", "high"); a.feed(t.data(), t.size());
    Bytes pk(188, 0xFF); pk[0] = 0x47; pk[1] = 0x40 | 0; pk[2] = 0; pk[3] = 0x30 | 9;  // afc=3, cc jumps to 9
    pk[4] = 1; pk[5] = 0x80;                                          // adaptation: discontinuity
    pk[6] = 0;                                                        // pointer_field
    Bytes s = pat({{1, 0x100}}); std::memcpy(&pk[7], s.data(), s.size());
    a.feed(pk.data(), pk.size());
    CHECK(a.stats().continuityErrors == 0);
    int pm = 0; Bytes tp = packetize(0x100, pmt(1, 0x101, {{0x1B, 0x101}}), pm); a.feed(tp.data(), tp.size());
    CHECK(a.result() && a.result()->toJson().find("\"requestId\":\"req-1\"") != std::string::npos && a.result()->service == "svc" && a.result()->quality == "high");
  }
  DONE();
}
