// TC-U05 (arbitration) and TC-U06 (timeout/recovery) with fake clock/player.
#include <vector>
#include "check.hpp"
#include "m14/controller.hpp"
using namespace m14;
constexpr int64_t MS = 1000, S = 1000000;

struct FakeClock : IClock { int64_t t = 1 * S; int64_t nowUs() const override { return t; } };
struct FakePb : IPlayback {
  std::vector<PlaybackRequest> started; std::vector<uint64_t> cancelled;
  void start(const PlaybackRequest& r) override { started.push_back(r); }
  void cancel(uint64_t g) override { cancelled.push_back(g); }
  void setGain(float) override {}
};
struct Rig {
  FakeClock c; FakePb p; Controller k{c, p};
  Rig() { k.setCatalogue({{"s3", 3}, {"s1", 1}, {"s2", 2}}); }  // unsorted on purpose
  uint64_t gen() { return p.started.back().generation; }
  int64_t pos = 0;  // content position being rendered (test oracle)
  void advance(int64_t us) { c.t += us; k.tick(); }
  // Advance while the (fake) player keeps reporting rendered samples each second.
  void advanceMedia(int64_t us) {
    while (us > 0) { int64_t d = us < S ? us : S; c.t += d; pos += d; us -= d;
      k.onPresentedSample(gen(), pos); k.tick(); }
  }
  void live(const char* svc = nullptr) {  // tune and complete a live render
    if (svc) k.zapService(svc); else k.zapNext();
    k.onRendered(gen(), 0);
    k.setLiveAnchor(500 * S, c.t);  // live is 500 s into the timeline now
    k.onPresentedSample(gen(), 500 * S); pos = 500 * S;
  }
};

int main() {
  {  // order, wrap, invalid number, initial tune
    Rig r;
    r.k.zapNext();
    CHECK(r.p.started.back().service == "s1");  // first by number
    r.k.onRendered(r.gen(), 0);
    CHECK(r.k.snapshot().state == State::Live);
    r.advance(600 * MS);
    r.k.zapNext(); CHECK(r.p.started.back().service == "s2"); r.k.onRendered(r.gen(), 0);
    r.advance(600 * MS);
    r.k.zapNext(); CHECK(r.p.started.back().service == "s3"); r.k.onRendered(r.gen(), 0);
    r.advance(600 * MS);
    r.k.zapNext(); CHECK(r.p.started.back().service == "s1");  // wrap last->first
    r.k.onRendered(r.gen(), 0);
    r.advance(600 * MS);
    r.k.zapPrevious(); CHECK(r.p.started.back().service == "s3");  // wrap first->last
    r.k.onRendered(r.gen(), 0);
    size_t n = r.p.started.size();
    r.advance(600 * MS);
    r.k.zapNumber(99);
    CHECK(r.p.started.size() == n && r.k.snapshot().state == State::Live);  // silently ignored
    r.k.zapNumber(2); CHECK(r.p.started.back().service == "s2");
  }
  {  // U05: 2@0, 3@150, 1@400 -> only last at expiry, >=500 ms gap
    Rig r;
    r.k.zapService("s1"); r.k.onRendered(r.gen(), 0);
    r.advance(1 * S);
    const int64_t t0 = r.c.t;
    r.k.zapService("s2");                      // initiated immediately
    r.advance(150 * MS); r.k.zapService("s3"); // queued
    r.advance(250 * MS); r.k.zapService("s1"); // queued, replaces s3
    CHECK(r.p.started.size() == 2);            // only s1(initial) and s2 so far
    r.advance(99 * MS); CHECK(r.p.started.size() == 2);   // 499 ms: not yet
    r.advance(1 * MS);                                    // 500 ms
    CHECK(r.p.started.size() == 3 && r.p.started.back().service == "s1");
    CHECK(r.k.initiations().back().atUs - r.k.initiations()[r.k.initiations().size() - 2].atUs >= 500 * MS);
    CHECK(r.k.initiations().back().atUs == t0 + 500 * MS);
    // obsolete completion for the s2 generation must be ignored
    uint64_t oldGen = r.p.started[1].generation;
    r.k.onRendered(oldGen, 0);
    CHECK(r.k.snapshot().state == State::Starting);
    r.k.onRendered(r.gen(), 0);
    CHECK(r.k.snapshot().active == std::optional<std::string>("s1"));
    // zap during pending rewind is allowed (zap supersedes)
  }
  {  // rewind/quality/GoLive arbitration
    Rig r; r.live("s1");
    r.advanceMedia(100 * S);  // presented == live == 600 s
    r.k.setLiveAnchor(600 * S, r.c.t);
    r.k.rewind(1);
    CHECK(r.k.snapshot().state == State::Switching && r.p.started.back().mode == Mode::Rewind);
    const int64_t tgt = *r.p.started.back().targetUs;
    CHECK(tgt == 570 * S);  // presented(600) - 30 s
    uint64_t rg = r.gen();
    r.k.rewind(1);                      // second confirmation while pending: blocked
    r.k.selectQuality(Quality::Low);    // blocked during transition
    CHECK(r.gen() == rg);
    r.k.goLive();                       // Go Live supersedes pending rewind
    CHECK(r.gen() == rg + 1 && r.p.started.back().mode == Mode::Live);
    r.k.onRendered(rg, 0);              // obsolete completion ignored
    CHECK(r.k.snapshot().state == State::Switching);
    r.k.onRendered(r.gen(), 0);
    CHECK(r.k.snapshot().state == State::Live);
    r.k.goLive();                       // stable live: no-op
    CHECK(r.gen() == rg + 1);
  }
  {  // quality: same no-op; live keeps live; rewind keeps position; indicator after render only
    Rig r; r.live("s1");
    r.k.selectQuality(Quality::High); CHECK(r.p.started.size() == 1);
    r.k.selectQuality(Quality::Low);
    CHECK(r.p.started.back().mode == Mode::Live && !r.p.started.back().targetUs);
    CHECK(r.k.snapshot().state == State::Switching && !r.k.snapshot().quality);  // not shown yet
    r.k.onRendered(r.gen(), 0);
    CHECK(*r.k.snapshot().quality == Quality::Low);
    r.advanceMedia(200 * S); r.k.setLiveAnchor(700 * S, r.c.t);  // presented == live == 700
    r.k.rewind(2);
    r.k.onRendered(r.gen(), 640 * S); r.pos = 640 * S;   // presenting historical at 640 s
    CHECK(r.k.snapshot().state == State::Rewind && *r.k.snapshot().quality == Quality::Low);
    r.advanceMedia(20 * S);             // presented 660, live 720
    r.k.setLiveAnchor(720 * S, r.c.t);
    auto d = r.k.snapshot().delayUs;
    CHECK(d && *d == 60 * S);
    r.k.selectQuality(Quality::High);
    CHECK(r.p.started.back().mode == Mode::Rewind && *r.p.started.back().targetUs == 660 * S);
    CHECK(r.p.started.back().quality == Quality::High);  // rewind quality change keeps position
  }
  {  // boundary: clamp and no earlier content
    Rig r; r.live("s1");
    r.k.setLiveAnchor(100 * S, r.c.t);
    r.k.onPresentedSample(r.gen(), 20 * S);
    r.k.rewind(2);  // 20 - 60 < 0 -> clamp to 0
    CHECK(*r.p.started.back().targetUs == 0 && r.k.snapshot().notice == Notice::BoundaryReached);
    r.k.onRendered(r.gen(), 0);
    size_t n = r.p.started.size();
    r.k.rewind(1);  // at 0: no additional rewind
    CHECK(r.p.started.size() == n && r.k.snapshot().notice == Notice::NoEarlierContent
          && r.k.snapshot().state == State::Rewind);
  }
  {  // U06: accepted without render -> 10 s deadline, restore once, no stale success
    Rig r; r.live("s1");
    r.k.setLiveAnchor(100 * S, r.c.t);
    r.k.onPresentedSample(r.gen(), 100 * S);
    r.k.rewind(1);                         // pending, never renders
    uint64_t rg = r.gen();
    r.advance(9 * S + 999 * MS); CHECK(r.k.snapshot().state == State::Switching);
    r.advance(1 * MS);                     // 10 s: failure -> one restoration attempt
    CHECK(r.k.snapshot().state == State::Recovering && r.gen() == rg + 1);
    CHECK(r.k.snapshot().error == ErrorCode::Timeout);
    r.k.onRendered(rg, 0);                 // stale render must not mark success
    CHECK(r.k.snapshot().state == State::Recovering);
    r.advance(10 * S);                     // restore also fails at its own 10 s
    CHECK(r.k.snapshot().state == State::Unavailable && r.k.snapshot().error == ErrorCode::RestoreFailed);
    size_t n = r.p.started.size();
    r.advance(30 * S); CHECK(r.p.started.size() == n);  // no unbounded retry
    r.k.goLive();                          // recovery action remains available
    CHECK(r.p.started.size() == n + 1 && r.p.started.back().mode == Mode::Live);
  }
  {  // media loss at 5 s -> recovery; release during pending -> Released
    Rig r; r.live("s1");
    r.k.onPresentedSample(r.gen(), 500 * S);
    r.advance(4 * S + 900 * MS); CHECK(r.k.snapshot().state == State::Live);
    r.advance(100 * MS);
    CHECK(r.k.snapshot().state == State::Recovering && r.k.snapshot().error == ErrorCode::MediaLost);
    r.k.release();
    CHECK(r.k.snapshot().state == State::Released);
    size_t n = r.p.started.size();
    r.k.onRendered(r.gen(), 0); r.k.zapNext(); r.k.goLive(); r.advance(20 * S);
    CHECK(r.k.snapshot().state == State::Released && r.p.started.size() == n);
  }
  {  // failure of first zap with no prior playback -> Unavailable, retry via zap
    Rig r; r.k.zapService("s1"); r.k.onFailed(r.gen());
    CHECK(r.k.snapshot().state == State::Unavailable && r.k.snapshot().error == ErrorCode::PlaybackFailed);
    r.advance(1 * S); r.k.zapService("s1");
    CHECK(r.k.snapshot().state == State::Starting);
  }
  {  // zap deadline includes rate-limit wait: queued command + 10 s
    Rig r; r.live("s1"); r.advance(1 * S);
    r.k.zapService("s2");                 // t0 initiated
    r.advance(200 * MS); r.k.zapService("s3");  // queued at t0+200
    r.advance(300 * MS);                  // dispatched at t0+500
    CHECK(r.p.started.back().service == "s3");
    r.advance(9 * S + 699 * MS); CHECK(r.k.snapshot().state == State::Starting);
    r.advance(1 * MS);                    // t0+200+10s
    CHECK(r.k.snapshot().state != State::Starting);
  }
  DONE();
}
