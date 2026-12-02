#include "m14/timeline.hpp"

#include <limits>

namespace m14 {

bool checkedSub(int64_t a, int64_t b, int64_t* out) {
  return !__builtin_sub_overflow(a, b, out);
}
bool checkedMul(int64_t a, int64_t b, int64_t* out) {
  return !__builtin_mul_overflow(a, b, out);
}

std::optional<Timeline> Timeline::create(std::vector<Programme> programmes) {
  if (programmes.empty()) return std::nullopt;
  Timeline t;
  int64_t sum = 0;
  for (const auto& p : programmes) {
    if (p.durationUs <= 0) return std::nullopt;
    t.prefix_.push_back(sum);
    if (__builtin_add_overflow(sum, p.durationUs, &sum)) return std::nullopt;
  }
  t.total_ = sum;
  t.programmes_ = std::move(programmes);
  return t;
}

std::optional<TimelinePosition> Timeline::locate(int64_t tUs) const {
  if (total_ <= 0) return std::nullopt;
  int64_t cycle = tUs / total_;
  int64_t local = tUs % total_;
  if (local < 0) {  // floor division
    local += total_;
    --cycle;
  }
  // Half-open intervals [prefix_i, prefix_i + duration_i).
  size_t lo = 0, hi = prefix_.size();
  while (hi - lo > 1) {
    size_t mid = lo + (hi - lo) / 2;
    if (prefix_[mid] <= local) lo = mid; else hi = mid;
  }
  return TimelinePosition{cycle, local, lo, local - prefix_[lo]};
}

std::string Timeline::occurrenceId(const std::string& instanceId,
                                   const std::string& serviceId, int64_t cycle,
                                   size_t index) const {
  return instanceId + ":" + serviceId + ":" + std::to_string(cycle) + ":" +
         std::to_string(index);
}

RewindTarget computeRewindTarget(int64_t presentedUs, int64_t steps,
                                 int64_t liveUs) {
  if (steps <= 0 || presentedUs < 0 || presentedUs > liveUs)
    return {RewindOutcome::Invalid, 0, 0};
  int64_t delta;
  if (!checkedMul(steps, kRewindStepUs, &delta))
    return {RewindOutcome::Invalid, 0, 0};
  int64_t req;
  if (!checkedSub(presentedUs, delta, &req))
    return {RewindOutcome::Invalid, 0, 0};
  if (req >= 0) return {RewindOutcome::Ok, req, req};
  if (presentedUs == 0) return {RewindOutcome::NoEarlierContent, req, 0};
  return {RewindOutcome::Clamped, req, 0};
}

}  // namespace m14
