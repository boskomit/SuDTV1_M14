// NFR-14 / TC-A10 (host): audio/video synchronization at the presentation instant, measured on independent cues.
// Video cue: the frame whose burned-in frame number is a multiple of 25 (start of a second). Audio cue: onset of the
// 100 ms loud beep generated at every second start (prepare_media.py). Both instants come from the pipeline clock at the sink.
// Cues are paired by nearest time; |audio - video| must be <= 150 ms. Runs live and historical playback in both qualities.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>
#include "session_runtime.hpp"
using namespace m14;
using Clk = std::chrono::steady_clock;

static std::mutex pm;
struct Cue { uint64_t gen; int64_t atUs; };
static std::vector<Cue> vcues, acues;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s: ", #c); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } else { std::printf("ok   %s: ", #c); std::printf(__VA_ARGS__); std::printf("\n"); } fflush(stdout); } while (0)

static int frameNumber(const uint8_t* y, int w, int h, int stride) {
  const int nb = 18, bw = w / nb, row = h - 12; int n = 0;
  for (int i = 0; i < 14; ++i) { long sum = 0; for (int dx = -2; dx <= 2; ++dx) sum += y[row * stride + i * bw + bw / 2 + dx]; if ((sum / 5) > 128) n |= 1 << i; }
  return n;
}

struct Sink : IEventSink {
  std::mutex mx; Snapshot snap; bool haveCat = false;
  void onPlayback(const Snapshot& s, float, bool) override { std::lock_guard<std::mutex> l(mx); snap = s; }
  void onCatalogue(const CatalogueData&, const MetadataStatus&) override { std::lock_guard<std::mutex> l(mx); haveCat = true; }
  void onEpg(const EpgData&, bool) override {} void onMetadataStatus(const MetadataStatus&) override {}
  void onPsi(uint64_t, const std::string&, const std::string&) override {} void onTrace(const std::string&) override {}
  Snapshot get() { std::lock_guard<std::mutex> l(mx); return snap; }
};
template <class F> static bool waitFor(F f, int ms) { for (int i = 0; i < ms / 20; ++i) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(20)); } return false; }

// Window of audio samples -> beep onsets (quiet level ~0.2 of the loud level in the source; threshold at 60% of the loud peak).
struct BeepDetector {
  bool high = false; float peak = 0; int64_t lastAt = 0;
  void feed(uint64_t gen, int64_t at, int rate, int ch, const float* s, int frames) {
    for (int i = 0; i < frames; i += 48) {                              // 1 ms windows at 48 kHz
      float m = 0; for (int k = i; k < std::min(frames, i + 48); ++k) m = std::max(m, std::fabs(s[k * ch]));
      peak = std::max(peak * 0.99999f, m);
      const bool nowHigh = m > 0.6f * peak && peak > 0.03f;
      if (nowHigh && !high && (lastAt == 0 || (at + int64_t(i) * 1000000 / rate) - lastAt > 700000)) {
        int64_t onset = at + int64_t(i) * 1000000 / rate; lastAt = onset;
        std::lock_guard<std::mutex> l(pm); acues.push_back({gen, onset});
      }
      high = nowHigh;
    }
  }
};
static BeepDetector det;
static std::atomic<long> audioCalls{0}; static std::atomic<float> audioMax{0};

static void measure(const char* label, uint64_t gen, double& worst, size_t& pairs) {
  std::vector<int64_t> a, v;
  { std::lock_guard<std::mutex> l(pm); for (auto& c : acues) if (c.gen == gen) a.push_back(c.atUs); for (auto& c : vcues) if (c.gen == gen) v.push_back(c.atUs); }
  worst = 0; pairs = 0;
  for (int64_t at : a) {
    int64_t best = INT64_MAX; for (int64_t vt : v) if (std::llabs(vt - at) < std::llabs(best)) best = vt - at;
    if (best == INT64_MAX || std::llabs(best) > 500000) continue;
    worst = std::max(worst, std::fabs(double(best)) / 1000); ++pairs;
  }
  std::printf("   %s: %zu audio cues, %zu video cues, %zu pairs, worst |skew| %.0f ms\n", label, a.size(), v.size(), pairs, worst);
}

int main(int argc, char** argv) {
  std::string host = argc > 1 ? argv[1] : "127.0.0.1";
  Sink sink; SessionConfig cfg;
  cfg.metadataBase = "http://" + host + ":" + (getenv("M14_META_PORT") ? getenv("M14_META_PORT") : "8080"); cfg.dbPath = ":memory:"; cfg.sessionToken = "av" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(Clk::now().time_since_epoch()).count() % 100000);
  cfg.gst.anchorBase = cfg.metadataBase; cfg.gst.fakeSinks = true; cfg.gst.preferMediaCodec = false; cfg.gst.frameProbeAll = true;
  cfg.gst.frameProbe = [](uint64_t g, int64_t, const uint8_t* y, int w, int h, int stride, int64_t at) { if (frameNumber(y, w, h, stride) % 25 == 0) { std::lock_guard<std::mutex> l(pm); vcues.push_back({g, at}); } };
  cfg.gst.audioProbe = [](uint64_t g, int64_t at, int rate, int ch, const float* s, int frames) { ++audioCalls; for (int i = 0; i < frames; ++i) audioMax = std::max(audioMax.load(), std::fabs(s[i * ch])); det.feed(g, at, rate, ch, s, frames); };
  double worstAll = 0; size_t pairsAll = 0;
  {
    SessionRuntime rt(cfg, sink);
    waitFor([&] { std::lock_guard<std::mutex> l(sink.mx); return sink.haveCat; }, 8000);
    std::this_thread::sleep_for(std::chrono::seconds(1));
    auto run = [&](const char* label, std::function<void()> act, State st) {
      uint64_t g0 = sink.get().generation; act();
      CHECK(waitFor([&] { auto s = sink.get(); return s.state == st && s.generation > g0; }, 12000), "%s presents", label);
      uint64_t g = sink.get().generation; det.high = false; det.lastAt = 0;
      std::this_thread::sleep_for(std::chrono::seconds(14));
      double w; size_t p; measure(label, g, w, p);
      CHECK(p >= 10 && w <= 150, "%s: %zu cue pairs measured, worst skew %.0f ms (limit 150 ms, >= 10 cues)", label, p, w);
      worstAll = std::max(worstAll, w); pairsAll += p;
    };
    run("live/high", [&] { rt.tune("svc-one"); }, State::Live);
    run("live/low", [&] { rt.selectQuality(Quality::Low); }, State::Live);
    run("historical/low", [&] { rt.rewind(1); }, State::Rewind);
    run("historical/high", [&] { rt.selectQuality(Quality::High); }, State::Rewind);
  }
  { std::lock_guard<std::mutex> l(pm); std::printf("total audio cues %zu (gens:", acues.size()); for (size_t i = 0; i < acues.size() && i < 4; ++i) std::printf(" %llu", (unsigned long long)acues[i].gen); std::printf("), video cues %zu\n", vcues.size()); }
  std::printf("audio probe calls %ld, max |sample| %.4f\n", audioCalls.load(), audioMax.load());
  std::printf("TOTAL: %zu cue pairs, worst skew %.0f ms\n", pairsAll, worstAll);
  std::puts(fails ? "AVSYNC CHECK FAILED" : "AVSYNC CHECK OK");
  return fails ? 1 : 0;
}
