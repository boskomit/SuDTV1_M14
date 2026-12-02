#include "m14/pts.hpp"

namespace m14 {
constexpr int64_t kWrap = int64_t(1) << 33;

int64_t unwrapPts33(int64_t prev, uint64_t pts33) {
  int64_t base = prev - (prev % kWrap);
  if (prev < 0) base = 0;
  int64_t cand = base + int64_t(pts33 & (kWrap - 1));
  // choose the representative closest to prev
  if (cand - prev > kWrap / 2) cand -= kWrap;
  else if (prev - cand > kWrap / 2) cand += kWrap;
  return cand;
}

static bool hasSps(const uint8_t* d, size_t n) {  // H.264 NAL type 7 behind a 00 00 01 start code
  for (size_t i = 0; i + 3 < n; ++i)
    if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1 && (d[i + 3] & 0x1F) == 7) return true;
  return false;
}

void VideoPtsTracker::feed(const uint8_t* d, size_t n) {
  for (size_t i = 0; i + 188 <= n; i += 188) {
    const uint8_t* p = d + i;
    if (p[0] != 0x47 || (p[1] & 0x80) || !(p[1] & 0x40)) continue;
    const uint16_t pid = ((p[1] & 0x1F) << 8) | p[2];
    const int afc = (p[3] >> 4) & 3;
    if (afc == 0 || afc == 2) continue;
    size_t off = 4;
    if (afc == 3) off = 5 + size_t(p[4]);
    if (off + 14 > 188 || p[off] != 0 || p[off + 1] != 0 || p[off + 2] != 1) continue;
    if ((p[off + 3] & 0xF0) != 0xE0) continue;            // not a video PES
    if (pid_ != 0xFFFF && pid != pid_) continue;          // lock onto the first video PID
    if (!(p[off + 7] & 0x80)) continue;
    pid_ = pid;
    const uint8_t* q = p + off + 9;
    uint64_t pts = (uint64_t((q[0] >> 1) & 7) << 30) | (uint64_t(q[1]) << 22) | (uint64_t(q[2] >> 1) << 15) | (uint64_t(q[3]) << 7) | (q[4] >> 1);
    int64_t ext = last_ ? unwrapPts33(*last_, pts) : int64_t(pts);
    if (!first_) first_ = ext;
    const size_t hdr = 9 + size_t(p[off + 8]);            // PES header length
    if (!firstIdr_ && off + hdr < 188 && hasSps(p + off + hdr, 188 - off - hdr)) firstIdr_ = ext;
    last_ = ext;
    recent_.push_back(ext);
    ++count_;
    if (recent_.size() > 512) recent_.pop_front();
  }
}
}  // namespace m14
