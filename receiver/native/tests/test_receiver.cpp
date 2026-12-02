// Receiver-level checks: clock correlation (TR-16), request ids/instances (TR-20/21), gain model (TR-10),
// surface lifecycle (TR-07), typed errors (TR-32), evidence traces (TR-34).
#include <map>
#include <set>
#include <vector>
#include "check.hpp"
#include "m14/receiver.hpp"
using namespace m14;

struct Clk : IWallClock { int64_t mono = 1000000, utc = 1700000000000; int64_t nowUs() const override { return mono; } int64_t utcMs() const override { return utc; }
  void adv(int64_t us) { mono += us; utc += us / 1000; } };
struct Net : IMetadataClient { std::vector<MetaRequest> reqs; void fetch(const MetaRequest& r) override { reqs.push_back(r); } void cancel(uint64_t) override {}
  MetaRequest last(MetaKind k) { for (auto it = reqs.rbegin(); it != reqs.rend(); ++it) if (it->kind == k) return *it; return {}; } };
struct Cache : ICache { std::optional<CachedBlob> loadCatalogue() override { return std::nullopt; } bool storeCatalogue(const CachedBlob&) override { return true; }
  std::optional<CachedBlob> loadEpg(const std::string&) override { return std::nullopt; } bool storeEpg(const std::string&, const CachedBlob&) override { return true; }
  bool dropEpgExcept(const std::vector<std::string>&) override { return true; } };
struct Sink : IEventSink { std::vector<std::string> traces; Snapshot snap; float vol = 0; bool muted = false;
  void onPlayback(const Snapshot& s, float v, bool m) override { snap = s; vol = v; muted = m; }
  void onCatalogue(const CatalogueData&, const MetadataStatus&) override {}
  void onEpg(const EpgData&, bool) override {} void onMetadataStatus(const MetadataStatus&) override {}
  void onPsi(uint64_t, const std::string&, const std::string&) override {}
  void onTrace(const std::string& l) override { traces.push_back(l); }
  bool has(const std::string& s) { for (auto& t : traces) if (t.find(s) != std::string::npos) return true; return false; } };
struct Pb : IPlayback { std::vector<PlaybackRequest> started; std::vector<uint64_t> cancelled; float gain = -1;
  void start(const PlaybackRequest& r) override { started.push_back(r); } void cancel(uint64_t g) override { cancelled.push_back(g); } void setGain(float g) override { gain = g; } };

static std::string cat(const std::string& inst) {
  return "{\"schemaVersion\":1,\"complete\":true,\"revision\":\"r\",\"broadcastInstanceId\":\"" + inst + "\",\"epochUtcMs\":1,\"serverUtcMs\":2,\"services\":["
    "{\"id\":\"s1\",\"number\":1,\"name\":\"A\",\"variants\":[{\"id\":\"high\",\"label\":\"High\",\"rtspUri\":\"rtsp://h/s1/high\"},{\"id\":\"low\",\"label\":\"Low\",\"rtspUri\":\"rtsp://h/s1/low\"}]},"
    "{\"id\":\"s2\",\"number\":2,\"name\":\"B\",\"variants\":[{\"id\":\"high\",\"label\":\"High\",\"rtspUri\":\"rtsp://h/s2/high\"},{\"id\":\"low\",\"label\":\"Low\",\"rtspUri\":\"rtsp://h/s2/low\"}]}]}";
}
static std::string clockJson(const std::string& inst, int64_t liveUs) { return "{\"instance\":\"" + inst + "\",\"epochUtcMs\":1,\"livePositionUs\":" + std::to_string(liveUs) + ",\"serverUtcMs\":2}"; }
static MetaResponse resp(const MetaRequest& q, int st, const std::string& body, int64_t sent, int64_t recv) { MetaResponse r; r.token = q.token; r.kind = q.kind; r.serviceId = q.serviceId; r.httpStatus = st; r.body = body; r.sentMonoUs = sent; r.receivedMonoUs = recv; return r; }
constexpr int64_t S = 1000000;

struct Rig {
  Clk clk; Net net; Cache cache; Sink sink; Pb pb; Receiver r{clk, net, cache, pb, sink, "tok"};
  void boot(const std::string& inst = "i1") {
    r.start();
    r.onMetadataResponse(resp(net.last(MetaKind::Catalogue), 200, cat(inst), clk.mono, clk.mono));
  }
  void clockOk(const std::string& inst, int64_t live, int64_t rtt = 20000) {
    auto q = net.last(MetaKind::Clock); r.onMetadataResponse(resp(q, 200, clockJson(inst, live), clk.mono - rtt, clk.mono));
  }
  void playLive(const char* svc = "s1") { r.tune(svc); r.onRendered(pb.started.back().generation, 0); }
};

int main() {
  {  // request ids: unique, namespaced by the broadcast instance; instance carried for anchor validation
    Rig g; g.boot("inst-A"); g.playLive();
    CHECK(g.pb.started.size() == 1);
    auto& q = g.pb.started[0];
    CHECK(q.requestId.rfind("inst-A.tok.", 0) == 0 && q.instanceId == "inst-A" && q.rtspBase == "rtsp://h/s1/high");
    g.clk.adv(1 * S); g.r.tune("s2");
    CHECK(g.pb.started.size() == 2);
    std::set<std::string> ids; for (auto& p : g.pb.started) ids.insert(p.requestId);
    CHECK(ids.size() == 2);
    CHECK(g.sink.has("ev=command") && g.sink.has("ev=dispatch") && g.sink.has("req=inst-A.tok."));
  }
  {  // clock correlation: no timing reference => no fabricated rewind; RTT and instance checks
    Rig g; g.boot(); g.playLive();
    g.r.onSample(g.pb.started.back().generation, 500 * S);
    g.r.rewind(1);
    CHECK(g.sink.snap.notice == Notice::TimingUnavailable && g.pb.started.size() == 1);     // no live reference yet
    g.clockOk("i1", 500 * S, 600000);                                                       // RTT 600 ms: rejected
    g.r.rewind(1); CHECK(g.pb.started.size() == 1);
    g.clk.adv(1 * S); g.r.tick();                                                           // retry period while no valid sample
    g.clk.adv(2 * S); g.r.tick();
    g.clockOk("i1", 500 * S, 20000);                                                        // accepted, uncertainty 10 ms
    CHECK(g.sink.has("uncertainty_us=10000"));
    g.r.onSample(g.pb.started.back().generation, 500 * S);
    g.r.rewind(1);
    CHECK(g.pb.started.size() == 2 && g.pb.started.back().mode == Mode::Rewind);
    CHECK(g.pb.started.back().targetUs && *g.pb.started.back().targetUs > 400 * S && *g.pb.started.back().targetUs < 500 * S);
  }
  {  // stale reference expires (30 s) and mismatching instance is rejected
    Rig g; g.boot("i1"); g.playLive(); g.clockOk("i1", 500 * S);
    g.r.onSample(g.pb.started.back().generation, 500 * S);
    g.clk.adv(31 * S);
    g.r.onSample(g.pb.started.back().generation, 531 * S);
    g.r.rewind(1);
    CHECK(g.sink.snap.notice == Notice::TimingUnavailable);                                  // too old: never fabricate
    g.r.tick(); g.clockOk("i2", 600 * S);                                                   // different instance
    CHECK(g.sink.has("rejected instance mismatch"));
    g.r.rewind(1); CHECK(g.pb.started.size() == 1);
  }
  {  // new broadcast instance: namespace changes and the active service re-tunes live
    Rig g; g.boot("i1"); g.playLive(); g.clockOk("i1", 100 * S);
    size_t n = g.pb.started.size();
    g.clk.adv(1 * S);
    g.r.retryMetadata();
    g.r.onMetadataResponse(resp(g.net.last(MetaKind::Catalogue), 200, cat("i2"), g.clk.mono, g.clk.mono));
    CHECK(g.pb.started.size() == n + 1 && g.pb.started.back().instanceId == "i2" && g.pb.started.back().requestId.rfind("i2.tok.", 0) == 0);
    CHECK(g.pb.started.back().mode == Mode::Live);
  }
  {  // gain model: effective = mute ? 0 : volume * framework gain; retained across operations
    Rig g; g.boot(); g.r.setVolume(0.5f); CHECK(g.pb.gain > 0.499f && g.pb.gain < 0.501f);
    g.r.setFrameworkGain(0.5f); CHECK(g.pb.gain > 0.249f && g.pb.gain < 0.251f);
    g.r.setMuted(true); CHECK(g.pb.gain == 0.f && g.sink.muted);
    g.r.setMuted(false); CHECK(g.pb.gain > 0.249f);
    g.r.setVolume(7.f); CHECK(g.sink.vol == 1.f);
    g.playLive(); g.clk.adv(1 * S); g.r.tune("s2");
    CHECK(g.sink.vol == 1.f && !g.sink.muted);                                               // not reset by playback changes
  }
  {  // surface lifecycle: null surface prohibits success and suspends; reattach resumes in the same mode
    Rig g; g.boot(); g.clockOk("i1", 300 * S); g.playLive();
    g.r.onSample(g.pb.started.back().generation, 300 * S);
    g.r.setSurfaceAvailable(false);
    CHECK(g.sink.snap.state == State::Idle && !g.pb.cancelled.empty());
    uint64_t gen0 = g.pb.started.back().generation;
    g.r.onRendered(gen0, 1);                                                                 // late render after detach: ignored
    CHECK(g.sink.snap.state == State::Idle);
    g.r.setSurfaceAvailable(true);
    CHECK(g.pb.started.size() == 2 && g.pb.started.back().mode == Mode::Live && g.sink.snap.state == State::Recovering);
    g.r.onRendered(g.pb.started.back().generation, 0);
    CHECK(g.sink.snap.state == State::Live);
  }
  {  // typed failures
    Rig g; g.boot(); g.r.tune("s1");
    g.r.onFailed(g.pb.started.back().generation, ErrorCode::RtspRejected);
    CHECK(g.sink.snap.state == State::Unavailable && g.sink.snap.error == ErrorCode::RtspRejected && g.sink.has("ev=error"));
  }
  {  // release: nothing after release changes state; cleanup trace
    Rig g; g.boot(); g.playLive(); g.r.release();
    CHECK(g.sink.snap.state == State::Released && g.sink.has("ev=cleanup"));
    size_t n = g.pb.started.size(); g.r.tune("s2"); g.r.tick();
    CHECK(g.pb.started.size() == n);
  }
  DONE();
}
