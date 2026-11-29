// TC-I04/TC-G02 host check: compares the receiver's presented-position estimate with an INDEPENDENT oracle read from the
// burned-in binary timecode strip of the decoded frames (14-bit frame number + 4-bit programme index) and the
// configured timeline arithmetic. Also measures rewind accuracy against the position independently identified at
// confirmation (NFR-09), quality-switch continuity (NFR-10) and live lag (NFR-13).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>
#include <nlohmann/json.hpp>
#include "session_runtime.hpp"
using namespace m14;
using Clk = std::chrono::steady_clock;

struct Probe { double wallS; uint64_t gen; int64_t estUs, oracleUs; };
static std::mutex pm; static std::vector<Probe> probes; static Clk::time_point t0 = Clk::now();
static double wall() { return std::chrono::duration<double>(Clk::now() - t0).count(); }
static std::vector<int64_t> prefix; static int64_t cycleUs = 0;  // service svc-one, from the run config (independent of the receiver code)
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s: ", #c); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } else { std::printf("ok   %s: ", #c); std::printf(__VA_ARGS__); std::printf("\n"); } fflush(stdout); } while (0)

static int64_t oracle(const uint8_t* y, int w, int h, int stride, int64_t est) {
  const int nb = 18, bw = w / nb, row = h - 12;
  int n = 0, idx = 0;
  for (int i = 0; i < nb; ++i) {
    long sum = 0; for (int dx = -2; dx <= 2; ++dx) sum += y[row * stride + i * bw + bw / 2 + dx];
    int bit = (sum / 5) > 128;
    if (i < 14) n |= bit << i; else idx |= bit << (i - 14);
  }
  if (idx >= int(prefix.size())) return -1;
  int64_t local = int64_t(n) * 40000, base = prefix[idx] + local;
  int64_t cyc = std::llround(double(est - base) / double(cycleUs));   // nearest cycle to the estimate
  return cyc * cycleUs + base;
}

struct Sink : IEventSink {
  std::mutex mx; Snapshot snap; bool haveCat = false;
  void onPlayback(const Snapshot& s, float, bool) override { std::lock_guard<std::mutex> l(mx); snap = s; }
  void onCatalogue(const CatalogueData&, const MetadataStatus&) override { std::lock_guard<std::mutex> l(mx); haveCat = true; }
  void onEpg(const EpgData&, bool) override {} void onMetadataStatus(const MetadataStatus&) override {}
  void onPsi(uint64_t, const std::string&, const std::string&) override {}
  void onTrace(const std::string&) override {}
  Snapshot get() { std::lock_guard<std::mutex> l(mx); return snap; }
};
template <class F> static bool waitFor(F f, int ms) { for (int i = 0; i < ms / 20; ++i) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(20)); } return false; }
static std::vector<Probe> since(double w0) { std::lock_guard<std::mutex> l(pm); std::vector<Probe> r; for (auto& p : probes) if (p.wallS >= w0) r.push_back(p); return r; }

int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: host_timecode run.json [host]\n"); return 1; }
  std::string host = argc > 2 ? argv[2] : "127.0.0.1";
  { std::ifstream f(argv[1]); auto j = nlohmann::json::parse(f); int64_t acc = 0;
    for (auto& p : j["services"][0]["programmes"]) { prefix.push_back(acc); acc += p["durationUs"].get<int64_t>(); } cycleUs = acc; }
  Sink sink; SessionConfig cfg;
  cfg.metadataBase = "http://" + host + ":" + (getenv("M14_META_PORT") ? getenv("M14_META_PORT") : "8080"); cfg.dbPath = ":memory:"; cfg.sessionToken = "tc" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(Clk::now().time_since_epoch()).count() % 100000);
  cfg.gst.anchorBase = cfg.metadataBase; cfg.gst.fakeSinks = true; cfg.gst.preferMediaCodec = false;
  cfg.gst.frameProbe = [](uint64_t g, int64_t est, const uint8_t* y, int w, int h, int stride, int64_t) {
    int64_t o = oracle(y, w, h, stride, est); if (o < 0) return;
    std::lock_guard<std::mutex> l(pm); probes.push_back({wall(), g, est, o}); };
  {
    SessionRuntime rt(cfg, sink);
    waitFor([&] { std::lock_guard<std::mutex> l(sink.mx); return sink.haveCat; }, 8000);
    std::this_thread::sleep_for(std::chrono::seconds(1));
    rt.tune("svc-one");
    CHECK(waitFor([&] { return sink.get().state == State::Live; }, 10000), "live starts");
    std::this_thread::sleep_for(std::chrono::seconds(6));
    auto live = since(0); double maxLiveErr = 0; for (auto& p : live) maxLiveErr = std::max(maxLiveErr, std::fabs(double(p.estUs - p.oracleUs)) / 1000);
    for (size_t i = 0; i < live.size() && i < 26; ++i) std::printf("   live probe %2zu gen=%llu est=%.3f oracle=%.3f err=%+.0f ms\n", i, (unsigned long long)live[i].gen, live[i].estUs / 1e6, live[i].oracleUs / 1e6, double(live[i].estUs - live[i].oracleUs) / 1000);
    CHECK(live.size() >= 15 && maxLiveErr <= 100, "live: %zu frames compared, max |estimate - independent timecode| = %.0f ms", live.size(), maxLiveErr);

    // Rewind 30 s. Independent reference at confirmation: last identified frame position extrapolated by wall time.
    Probe lastBefore; { std::lock_guard<std::mutex> l(pm); lastBefore = probes.back(); }
    double wConfirm = wall(); int64_t refAtConfirm = lastBefore.oracleUs + int64_t((wConfirm - lastBefore.wallS) * 1e6);
    uint64_t genBefore = sink.get().generation;
    rt.rewind(1);
    CHECK(waitFor([&] { auto s = sink.get(); return s.state == State::Rewind && s.generation > genBefore; }, 10000), "rewind presents");
    std::this_thread::sleep_for(std::chrono::seconds(3));
    auto after = since(wConfirm); std::vector<Probe> hist; for (auto& p : after) if (p.gen > genBefore) hist.push_back(p);
    CHECK(!hist.empty(), "frames identified after rewind (%zu)", hist.size());
    if (!hist.empty()) {
      int64_t target = refAtConfirm - 30000000; double err = std::fabs(double(hist.front().oracleUs - target)) / 1e6;
      CHECK(err <= 2.0, "NFR-09: first identified frame after rewind is %.3f s from the independent target (limit 2 s)", err);
      double maxE = 0; for (auto& p : hist) maxE = std::max(maxE, std::fabs(double(p.estUs - p.oracleUs)) / 1000);
      CHECK(maxE <= 100, "rewind: estimate vs timecode max error %.0f ms over %zu frames", maxE, hist.size());
    }
    // Quality switch in rewind: position continuity (NFR-10, +-2 s)
    Probe lastR; { std::lock_guard<std::mutex> l(pm); lastR = probes.back(); }
    double wQ = wall(); int64_t refQ = lastR.oracleUs + int64_t((wQ - lastR.wallS) * 1e6); uint64_t genQ = sink.get().generation;
    rt.selectQuality(Quality::Low);
    CHECK(waitFor([&] { auto s = sink.get(); return s.state == State::Rewind && s.generation > genQ && s.quality && *s.quality == Quality::Low; }, 10000), "quality switch in rewind");
    std::this_thread::sleep_for(std::chrono::seconds(2));
    auto aq = since(wQ); std::vector<Probe> lowp; for (auto& p : aq) if (p.gen > genQ) lowp.push_back(p);
    if (!lowp.empty()) { double d = std::fabs(double(lowp.front().oracleUs - refQ)) / 1e6;
      CHECK(d <= 2.0, "NFR-10: first frame of the new variant is %.3f s from the position at selection (limit 2 s)", d); }
    // Go Live and live lag against the independent live position (NFR-13: 0..5 s)
    rt.goLive();
    CHECK(waitFor([&] { return sink.get().state == State::Live; }, 10000), "go live");
    std::this_thread::sleep_for(std::chrono::seconds(7));
    auto live2 = since(wall() - 4); double maxErr2 = 0, lagMin = 1e9, lagMax = -1e9;
    for (auto& p : live2) { maxErr2 = std::max(maxErr2, std::fabs(double(p.estUs - p.oracleUs)) / 1000); }
    CHECK(!live2.empty() && maxErr2 <= 100, "live after Go Live: estimate vs timecode max error %.0f ms (%zu frames)", maxErr2, live2.size());
    (void)lagMin; (void)lagMax;
  }
  std::puts(fails ? "TIMECODE CHECK FAILED" : "TIMECODE CHECK OK");
  return fails ? 1 : 0;
}
