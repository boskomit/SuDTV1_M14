// MPEG-TS video PES PTS extraction and 33-bit unwrap (TR-28). Used to validate the server anchor
// against the TS that was actually received.
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace m14 {

// Extends a 33-bit PTS relative to the previous extended value (handles wrap at 2^33).
int64_t unwrapPts33(int64_t previousExtended, uint64_t pts33);

// Tracks video PES PTS in the received TS without depending on PAT/PMT: video PES are recognised by stream_id
// 0xE0..0xEF. The first random-access access unit is the first video PES whose first TS payload carries an
// H.264 SPS (the prepared media repeats SPS/PPS at every IDR), i.e. the frame the decoder can start from.
class VideoPtsTracker {
 public:
  void reset() { first_.reset(); firstIdr_.reset(); last_.reset(); pid_ = 0xFFFF; recent_.clear(); count_ = 0; }
  // Feed 188-byte aligned TS (the PSI worker gives whole packets).
  void feed(const uint8_t* data, size_t len);
  std::optional<int64_t> firstPts() const { return first_; }       // first video PES seen (unwrapped 90 kHz)
  std::optional<int64_t> firstIdrPts() const { return firstIdr_; } // first video PES that starts with an SPS
  std::optional<int64_t> lastPts() const { return last_; }
  // Video PES counted since reset (absolute, in stream order) and the PTS (90 kHz, unwrapped) of the most recent ones,
  // oldest first. *baseIndex receives the absolute index of the first returned entry.
  uint64_t count() const { return count_; }
  std::vector<int64_t> recent(uint64_t* baseIndex) const {
    if (baseIndex) *baseIndex = count_ - recent_.size();
    return std::vector<int64_t>(recent_.begin(), recent_.end());
  }
 private:
  std::deque<int64_t> recent_;
  uint64_t count_ = 0;
  uint16_t pid_ = 0xFFFF;
  std::optional<int64_t> first_, firstIdr_, last_;
};

}  // namespace m14
