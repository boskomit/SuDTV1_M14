// Independently constructed PSI/TS fixtures (bitwise CRC oracle, different from the library table CRC).
#pragma once
#include <cstring>
#include <vector>
#include "m14/psi.hpp"
namespace fx {
using namespace m14;
using Bytes = std::vector<uint8_t>;

inline uint32_t crcBitwise(const Bytes& b) {  // different algorithm than library
  uint32_t c = 0xFFFFFFFF;
  for (uint8_t x : b) {
    c ^= uint32_t(x) << 24;
    for (int i = 0; i < 8; ++i) c = (c & 0x80000000) ? (c << 1) ^ 0x04C11DB7 : c << 1;
  }
  return c;
}
inline Bytes section(uint8_t tid, uint16_t idext, uint8_t ver, const Bytes& body, bool cur = true) {
  Bytes s{tid, 0, 0, uint8_t(idext >> 8), uint8_t(idext), uint8_t(0xC0 | (ver << 1) | cur), 0, 0};
  s.insert(s.end(), body.begin(), body.end());
  size_t len = s.size() - 3 + 4;
  s[1] = 0xB0 | ((len >> 8) & 0x0F);
  s[2] = len & 0xFF;
  uint32_t c = crcBitwise(s);
  for (int i = 3; i >= 0; --i) s.push_back(c >> (8 * i));
  return s;
}
inline Bytes pat(const std::vector<std::pair<int, int>>& e, uint8_t ver = 0) {
  Bytes b;
  for (auto& p : e) { b.push_back(p.first >> 8); b.push_back(p.first); b.push_back(0xE0 | (p.second >> 8)); b.push_back(p.second); }
  return section(0x00, 1, ver, b);
}
inline Bytes pmt(int prog, int pcr, const std::vector<std::pair<int, int>>& es, uint8_t ver = 0, int piLen = 0) {
  Bytes b{uint8_t(0xE0 | (pcr >> 8)), uint8_t(pcr), uint8_t(0xF0 | (piLen >> 8)), uint8_t(piLen)};
  for (int i = 0; i < piLen; ++i) b.push_back(0x00);
  for (auto& e : es) { b.push_back(e.first); b.push_back(0xE0 | (e.second >> 8)); b.push_back(e.second); b.push_back(0xF0); b.push_back(2); b.push_back(0x0A); b.push_back(0x00); }
  return section(0x02, prog, ver, b);
}
// Split sections into TS packets on pid; cc advances per pid via ref.
inline Bytes packetize(uint16_t pid, const Bytes& payloadStream, int& cc, bool leadPointer = true) {
  Bytes out;
  size_t off = 0; bool first = true;
  while (off < payloadStream.size()) {
    Bytes pk(188, 0xFF);
    pk[0] = 0x47; pk[1] = (first ? 0x40 : 0) | (pid >> 8); pk[2] = pid & 0xFF; pk[3] = 0x10 | (cc++ & 0x0F);
    size_t pos = 4;
    if (first && leadPointer) pk[pos++] = 0;
    size_t n = std::min(payloadStream.size() - off, 188 - pos);
    std::memcpy(&pk[pos], &payloadStream[off], n);
    off += n; first = false;
    out.insert(out.end(), pk.begin(), pk.end());
  }
  return out;
}
inline void app(Bytes& a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); }

}  // namespace fx
