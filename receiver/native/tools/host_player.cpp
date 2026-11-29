// End-to-end host driver: real Controller + real GstPlayback (fake sinks) against
// a running m14_streamd. Prints measurements; exit code 0 only if all checks hold.
// Evidence for host-level TC-I04 style checks; NOT an Android/TIF result.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include "gst_playback.hpp"
#include "http_get.hpp"
using namespace m14;
using Clk = std::chrono::steady_clock;
struct RealClock : IClock { int64_t nowUs() const override { return std::chrono::duration_cast<std::chrono::microseconds>(Clk::now().time_since_epoch()).count(); } };

static std::mutex mx;
static Controller* K;
static int fails = 0;
static int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clk::now().time_since_epoch()).count(); }
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s: ", #c); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } else { std::printf("ok   %s: ", #c); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Ev : PlaybackEvents {
  void onRendered(uint64_t g, int64_t c) override { std::lock_guard<std::mutex> l(mx); K->onRendered(g, c); std::printf("[%lld] RENDERED gen=%llu content=%.3fs\n", (long long)nowMs() % 100000, (unsigned long long)g, c / 1e6); }
  void onSample(uint64_t g, int64_t c) override { std::lock_guard<std::mutex> l(mx); K->onPresentedSample(g, c); }
  void onFailed(uint64_t g, const std::string& w) override { std::lock_guard<std::mutex> l(mx); std::printf("[%lld] FAILED gen=%llu %s\n", (long long)nowMs() % 100000, (unsigned long long)g, w.c_str()); K->onFailed(g); }
  void onPsi(uint64_t g, const PsiResult& r) override { std::printf("PSI gen=%llu %s\n", (unsigned long long)g, r.toJson().c_str()); }
  void onLog(const std::string& s) override { std::printf("  log: %s\n", s.c_str()); }
};

static bool waitState(State st, int ms) {
  for (int i = 0; i < ms / 20; ++i) { { std::lock_guard<std::mutex> l(mx); if (K->snapshot().state == st && !K->pending()) return true; } std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
  return false;
}
static int64_t json_i64(const std::string& b, const char* key) { auto p = b.find(std::string("\"") + key + "\":"); return p == std::string::npos ? -1 : atoll(b.c_str() + p + strlen(key) + 3); }

int main(int argc, char** argv) {
  std::string host = argc > 1 ? argv[1] : "127.0.0.1";
  RealClock clk; Ev ev;
  GstPlaybackConfig cfg;
  cfg.rtspBase = [&](const std::string& s, Quality q) { return "rtsp://" + host + ":8556/v1/play/" + s + (q == Quality::High ? "/high" : "/low"); };
  cfg.anchorBase = "http://" + host + ":8081"; cfg.fakeSinks = true;
  GstPlayback pb(cfg, ev);
  Controller k(clk, pb, "host"); K = &k;
  k.setCatalogue({{"svc-one", 1}, {"svc-two", 2}});
  auto syncClock = [&] {
    auto t0 = clk.nowUs(); auto h = httpGet(cfg.anchorBase + "/v1/clock", 1000); auto t1 = clk.nowUs();
    if (h.status != 200) return false;
    std::lock_guard<std::mutex> l(mx); k.setLiveAnchor(json_i64(h.body, "livePositionUs"), (t0 + t1) / 2); return true; };
  if (!syncClock()) { std::puts("clock unavailable"); return 2; }
  std::thread ticker([&] { for (;;) { { std::lock_guard<std::mutex> l(mx); k.tick(); } std::this_thread::sleep_for(std::chrono::milliseconds(50)); } });
  ticker.detach();
  std::thread resync([&] { for (;;) { std::this_thread::sleep_for(std::chrono::seconds(5)); syncClock(); } });
  resync.detach();

  { std::lock_guard<std::mutex> l(mx); k.zapNumber(1); }
  int64_t t0 = nowMs();
  CHECK(waitState(State::Live, 10000), "live starts (%lld ms)", (long long)(nowMs() - t0));
  std::this_thread::sleep_for(std::chrono::seconds(8));
  { std::lock_guard<std::mutex> l(mx); auto s = k.snapshot(); CHECK(s.state == State::Live && *s.active == "svc-one", "stable live on svc-one"); }

  // Rewind by 30 s (history available since startup must be >= 30 s)
  int64_t presentedAtConfirm, live0;
  { std::lock_guard<std::mutex> l(mx); presentedAtConfirm = 0; k.rewind(1); }
  t0 = nowMs();
  CHECK(waitState(State::Rewind, 10000), "rewind presents (%lld ms)", (long long)(nowMs() - t0));
  std::this_thread::sleep_for(std::chrono::seconds(4)); syncClock();
  { std::lock_guard<std::mutex> l(mx); auto s = k.snapshot();
    double delay = s.delayUs ? *s.delayUs / 1e6 : -1;
    CHECK(s.state == State::Rewind && delay > 27 && delay < 40, "delay behind live = %.1f s (expect ~30 + switch time)", delay); (void)presentedAtConfirm; (void)live0; }

  { std::lock_guard<std::mutex> l(mx); k.selectQuality(Quality::Low); }
  CHECK(waitState(State::Rewind, 10000), "quality switch in rewind keeps rewind mode");
  { std::lock_guard<std::mutex> l(mx); auto s = k.snapshot(); CHECK(s.quality && *s.quality == Quality::Low, "quality indicator Low after actual presentation"); }
  std::this_thread::sleep_for(std::chrono::seconds(3)); syncClock();
  { std::lock_guard<std::mutex> l(mx); auto s = k.snapshot(); double delay = s.delayUs ? *s.delayUs / 1e6 : -1; CHECK(delay > 27 && delay < 45, "delay after quality switch %.1f s", delay); }

  { std::lock_guard<std::mutex> l(mx); k.goLive(); }
  CHECK(waitState(State::Live, 10000), "go live returns to Live");
  std::this_thread::sleep_for(std::chrono::seconds(2));
  { std::lock_guard<std::mutex> l(mx); auto s = k.snapshot(); CHECK(s.mode == Mode::Live && s.quality && *s.quality == Quality::Low, "live keeps quality Low"); }

  { std::lock_guard<std::mutex> l(mx); k.zapNumber(2); }
  CHECK(waitState(State::Live, 10000), "zap to svc-two");
  { std::lock_guard<std::mutex> l(mx); auto s = k.snapshot(); CHECK(s.active && *s.active == "svc-two", "active svc-two"); }
  { std::lock_guard<std::mutex> l(mx); k.release(); }
  std::this_thread::sleep_for(std::chrono::seconds(2));
  auto h = httpGet(cfg.anchorBase + "/v1/clock", 1000);
  CHECK(json_i64(h.body, "activeSessions") == 0, "no active server sessions after release: %s", h.body.c_str());
  std::puts(fails ? "HOST E2E FAILED" : "HOST E2E OK");
  return fails ? 1 : 0;
}
