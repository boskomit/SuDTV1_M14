// TC-U01: independent expected vectors (playlist 120/180/60 s, epoch 0).
#include "check.hpp"
#include "m14/timeline.hpp"
using namespace m14;
constexpr int64_t S = 1000000;
int main() {
  auto tl = Timeline::create({{"A", 120 * S}, {"B", 180 * S}, {"C", 60 * S}});
  CHECK(tl && tl->cycleDurationUs() == 360 * S);
  auto at = [&](int64_t t) { return *tl->locate(t); };
  CHECK(at(0).programmeIndex == 0 && at(0).assetOffsetUs == 0 && at(0).cycle == 0);
  CHECK(at(119999999).programmeIndex == 0 && at(119999999).assetOffsetUs == 119999999);
  CHECK(at(120 * S).programmeIndex == 1 && at(120 * S).assetOffsetUs == 0);  // half-open
  CHECK(at(300 * S).programmeIndex == 2 && at(300 * S).assetOffsetUs == 0);
  CHECK(at(360 * S).cycle == 1 && at(360 * S).programmeIndex == 0);
  CHECK(at(515 * S).cycle == 1 && at(515 * S).programmeIndex == 1 && at(515 * S).assetOffsetUs == 35 * S);
  // negative schedule positions use floor division
  CHECK(at(-1).cycle == -1 && at(-1).programmeIndex == 2 && at(-1).localUs == 360 * S - 1);
  CHECK(!Timeline::create({}));
  CHECK(!Timeline::create({{"x", 0}}));
  CHECK(!Timeline::create({{"x", INT64_MAX}, {"y", 1}}));
  // large time stays deterministic
  auto big = tl->locate(1000000LL * 360 * S);
  CHECK(big && big->cycle == 1000000 && big->localUs == 0);
  // playable history
  CHECK(!Timeline::isPlayable(-1, 10) && Timeline::isPlayable(0, 10) && Timeline::isPlayable(10, 10) && !Timeline::isPlayable(11, 10));
  // rewind target math
  auto r = computeRewindTarget(100 * S, 1, 200 * S);
  CHECK(r.outcome == RewindOutcome::Ok && r.effectiveUs == 70 * S);
  r = computeRewindTarget(100 * S, 4, 200 * S);
  CHECK(r.outcome == RewindOutcome::Clamped && r.requestedUs == -20 * S && r.effectiveUs == 0);
  r = computeRewindTarget(20 * S, 2, 200 * S);
  CHECK(r.outcome == RewindOutcome::Clamped && r.requestedUs == -40 * S && r.effectiveUs == 0);
  r = computeRewindTarget(0, 1, 200 * S);
  CHECK(r.outcome == RewindOutcome::NoEarlierContent);
  CHECK(computeRewindTarget(300 * S, 1, 200 * S).outcome == RewindOutcome::Invalid);  // future
  CHECK(computeRewindTarget(10, INT64_MAX, 100).outcome == RewindOutcome::Invalid);   // overflow
  CHECK(computeRewindTarget(10, 0, 100).outcome == RewindOutcome::Invalid);
  CHECK(tl->occurrenceId("i", "s", 1, 2) == "i:s:1:2");
  DONE();
}
