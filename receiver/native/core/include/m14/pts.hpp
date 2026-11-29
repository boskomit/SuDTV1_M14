// MPEG-TS video PES PTS extraction and 33-bit unwrap (TR-28). Used to validate the server anchor
// against the TS that was actually received.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

namespace m14 {

// Extends a 33-bit PTS relative to the previous extended value (handles wrap at 2^33).
int64_t unwrapPts33(int64_t previousExtended, uint64_t pts33);

class VideoPtsTracker {
 public:
  void reset(uint16_t videoPid) { pid_ = videoPid; first_.reset(); last_.reset(); }
  // Feed 188-byte aligned TS (the PSI worker gives whole packets).
  void feed(const uint8_t* data, size_t len);
  std::optional<int64_t> firstPts() const { return first_; }  // unwrapped 90 kHz
  std::optional<int64_t> lastPts() const { return last_; }
 private:
  uint16_t pid_ = 0;
  std::optional<int64_t> first_, last_;
};

}  // namespace m14
