// End-to-end host driver: the SAME SessionRuntime (Receiver + libcurl + SQLite + GStreamer) that the Android JNI
// layer uses, against running head-end processes (scripts/run_head_end.sh). Fake sinks. Prints measurements;
// exit code 0 only if every check holds. Evidence for host-level checks, NOT an Android/TIF result.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include "session_runtime.hpp"
using namespace m14;
using Clk = std::chrono::steady_clock;

static int fails = 0;
static int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clk::now().time_since_epoch()).count(); }
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s: ", #c); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } else { std::printf("ok   %s: ", #c); std::printf(__VA_ARGS__); std::printf("\n"); } fflush(stdout); } while (0)

struct Sink : IEventSink {
  std::mutex mx; Snapshot snap; float vol = 0; bool muted = false; bool haveCat = false; size_t services = 0, epgCount = 0, psiCount = 0; std::string lastPsi;
  void onPlayback(const Snapshot& s, float v, bool m) override { std::lock_guard<std::mutex> l(mx); snap = s; vol = v; muted = m; }
  void onCatalogue(const CatalogueData& c, const MetadataStatus&) override { std::lock_guard<std::mutex> l(mx); haveCat = true; services = c.services.size(); }
  void onEpg(const EpgData& e, bool) override { std::lock_guard<std::mutex> l(mx); epgCount = e.programmes.size(); }
  void onMetadataStatus(const MetadataStatus&) override {}
  void onPsi(uint64_t, const std::string&, const std::string& j) override { std::lock_guard<std::mutex> l(mx); ++psiCount; lastPsi = j; }
  void onTrace(const std::string& l) override { std::printf("  %s\n", l.c_str()); fflush(stdout); }
  Snapshot get() { std::lock_guard<std::mutex> l(mx); return snap; }
};
template <class F> static bool waitFor(F f, int ms) { for (int i = 0; i < ms / 20; ++i) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(20)); } return false; }

int main(int argc, char** argv) {
  std::string host = argc > 1 ? argv[1] : "127.0.0.1";
  const char* db = argc > 2 ? argv[2] : ":memory:";
  Sink sink;
  SessionConfig cfg;
  cfg.metadataBase = "http://" + host + ":" + (getenv("M14_META_PORT") ? getenv("M14_META_PORT") : "8080"); cfg.dbPath = db; cfg.sessionToken = "host" + std::to_string(nowMs() % 100000);
  cfg.gst.anchorBase = "http://" + host + ":" + (getenv("M14_STREAM_HTTP_PORT") ? getenv("M14_STREAM_HTTP_PORT") : "8081"); cfg.gst.fakeSinks = true; cfg.gst.preferMediaCodec = false;
  {
    SessionRuntime rt(cfg, sink);
    CHECK(waitFor([&] { std::lock_guard<std::mutex> l(sink.mx); return sink.haveCat; }, 8000), "catalogue retrieved over libcurl (%zu services)", sink.services);
    std::this_thread::sleep_for(std::chrono::seconds(1));  // first clock sample
    int64_t t0 = nowMs(); rt.tune("svc-one");
    CHECK(waitFor([&] { auto s = sink.get(); return s.state == State::Live; }, 10000), "live starts (%lld ms)", (long long)(nowMs() - t0));
    CHECK(waitFor([&] { std::lock_guard<std::mutex> l(sink.mx); return sink.epgCount > 0; }, 6000), "EPG retrieved for the selected service (%zu programmes)", sink.epgCount);
    std::this_thread::sleep_for(std::chrono::seconds(8));
    { auto s = sink.get(); CHECK(s.state == State::Live && s.active && *s.active == "svc-one", "stable live on svc-one"); }
    { std::lock_guard<std::mutex> l(sink.mx); CHECK(sink.psiCount >= 1 && sink.lastPsi.find("\"pcrPid\":256") != std::string::npos && sink.lastPsi.find("\"requestId\":\"") != std::string::npos, "own PAT/PMT result attributed to the stream"); }

    t0 = nowMs(); rt.rewind(1);
    CHECK(waitFor([&] { auto s = sink.get(); return s.state == State::Rewind; }, 10000), "rewind presents (%lld ms)", (long long)(nowMs() - t0));
    std::this_thread::sleep_for(std::chrono::seconds(4));
    { auto s = sink.get(); double d = s.delayUs ? *s.delayUs / 1e6 : -1; CHECK(s.state == State::Rewind && d > 27 && d < 42, "delay behind live = %.1f s", d); }
    rt.selectQuality(Quality::Low);
    CHECK(waitFor([&] { auto s = sink.get(); return s.state == State::Rewind && s.quality && *s.quality == Quality::Low; }, 10000), "quality switch in rewind keeps rewind mode; indicator Low after presentation");
    std::this_thread::sleep_for(std::chrono::seconds(3));
    { auto s = sink.get(); double d = s.delayUs ? *s.delayUs / 1e6 : -1; CHECK(d > 27 && d < 48, "delay after quality switch %.1f s", d); }
    rt.goLive();
    CHECK(waitFor([&] { auto s = sink.get(); return s.state == State::Live; }, 10000), "go live returns to Live");
    std::this_thread::sleep_for(std::chrono::seconds(2));
    { auto s = sink.get(); CHECK(s.mode == Mode::Live && s.quality && *s.quality == Quality::Low, "live keeps quality Low"); }
    rt.setVolume(0.3f); rt.setMuted(true);
    rt.tune("svc-two");
    CHECK(waitFor([&] { auto s = sink.get(); return s.state == State::Live && s.active && *s.active == "svc-two"; }, 10000), "zap to svc-two");
    { std::lock_guard<std::mutex> l(sink.mx); CHECK(sink.muted && sink.vol > 0.29f && sink.vol < 0.31f, "volume/mute retained across playback changes"); }
    rt.setSurfaceAvailable(false);
    CHECK(waitFor([&] { return sink.get().state == State::Idle; }, 3000), "null surface stops presentation");
    rt.setSurfaceAvailable(true);
    CHECK(waitFor([&] { return sink.get().state == State::Live; }, 10000), "surface reattach resumes live");
  }  // destructor: release + teardown
  std::this_thread::sleep_for(std::chrono::seconds(2));
  std::puts(fails ? "HOST E2E FAILED" : "HOST E2E OK");
  return fails ? 1 : 0;
}
