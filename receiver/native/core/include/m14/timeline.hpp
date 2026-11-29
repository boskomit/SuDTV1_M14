// Global broadcast timeline arithmetic (TR-13). Positions are signed 64-bit
// microseconds since the broadcast epoch. All arithmetic is overflow-checked.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace m14 {

struct Programme {
  std::string assetId;
  int64_t durationUs;
};

struct TimelinePosition {
  int64_t cycle;        // floor(t / D); may be negative for schedule queries
  int64_t localUs;      // t mod D in [0, D)
  size_t programmeIndex;
  int64_t assetOffsetUs;  // localUs - prefix[programmeIndex]
};

class Timeline {
 public:
  // Returns nullopt if the playlist is empty, has non-positive durations or
  // the total duration overflows.
  static std::optional<Timeline> create(std::vector<Programme> programmes);

  int64_t cycleDurationUs() const { return total_; }
  const std::vector<Programme>& programmes() const { return programmes_; }
  int64_t prefixUs(size_t i) const { return prefix_[i]; }

  // Floor-division mapping, valid for negative t (schedule use only).
  std::optional<TimelinePosition> locate(int64_t tUs) const;

  // Playable history is [0, liveUs]. Targets <0 or >liveUs are not playable.
  static bool isPlayable(int64_t tUs, int64_t liveUs) {
    return tUs >= 0 && tUs <= liveUs;
  }

  // Occurrence ID: service, cycle and programme index (TR-13).
  std::string occurrenceId(const std::string& instanceId,
                           const std::string& serviceId, int64_t cycle,
                           size_t index) const;

 private:
  Timeline() = default;
  std::vector<Programme> programmes_;
  std::vector<int64_t> prefix_;
  int64_t total_ = 0;
};

// Checked helpers.
bool checkedSub(int64_t a, int64_t b, int64_t* out);
bool checkedMul(int64_t a, int64_t b, int64_t* out);

enum class RewindOutcome { Ok, Clamped, NoEarlierContent, Invalid };
struct RewindTarget {
  RewindOutcome outcome;
  int64_t requestedUs;  // P - 30s*n (valid unless Invalid)
  int64_t effectiveUs;  // clamped to earliest playable (0) when Clamped
};
// TR-30: target = presented - 30s*steps; clamp only if an earlier position
// exists; no additional rewind when already at the earliest position.
RewindTarget computeRewindTarget(int64_t presentedUs, int64_t steps,
                                 int64_t liveUs);

constexpr int64_t kRewindStepUs = 30LL * 1000000LL;

}  // namespace m14
