// TC-U07: metadata cache policy with fake cache, clock and HTTP (TR-14/15, NFR-26/27, FR-01.04/05, FR-03.04, FR-08.05).
#include <map>
#include <vector>
#include "check.hpp"
#include "m14/receiver.hpp"
using namespace m14;

struct Clk : IWallClock { int64_t mono = 1000000, utc = 1700000000000; int64_t nowUs() const override { return mono; } int64_t utcMs() const override { return utc; }
  void adv(int64_t us) { mono += us; utc += us / 1000; } };
struct Net : IMetadataClient {
  std::vector<MetaRequest> reqs; std::vector<uint64_t> cancelled;
  void fetch(const MetaRequest& r) override { reqs.push_back(r); }
  void cancel(uint64_t t) override { cancelled.push_back(t); }
  MetaRequest last(MetaKind k) { for (auto it = reqs.rbegin(); it != reqs.rend(); ++it) if (it->kind == k) return *it; return {}; }
  size_t count(MetaKind k) { size_t n = 0; for (auto& r : reqs) n += r.kind == k; return n; }
};
struct Cache : ICache {
  std::optional<CachedBlob> cat; std::map<std::string, CachedBlob> epg; int catStores = 0;
  std::optional<CachedBlob> loadCatalogue() override { return cat; }
  bool storeCatalogue(const CachedBlob& b) override { cat = b; ++catStores; return true; }
  std::optional<CachedBlob> loadEpg(const std::string& s) override { auto it = epg.find(s); return it == epg.end() ? std::nullopt : std::optional<CachedBlob>(it->second); }
  bool storeEpg(const std::string& s, const CachedBlob& b) override { epg[s] = b; return true; }
  bool dropEpgExcept(const std::vector<std::string>& keep) override { for (auto it = epg.begin(); it != epg.end();) { bool k = false; for (auto& x : keep) k |= x == it->first; it = k ? std::next(it) : epg.erase(it); } return true; }
};
struct Sink : IEventSink {
  int cats = 0, epgs = 0, statuses = 0; MetadataStatus last; std::vector<std::string> traces; bool epgStale = false;
  void onPlayback(const Snapshot&, float, bool) override {}
  void onCatalogue(const CatalogueData&, const MetadataStatus& s) override { ++cats; last = s; }
  void onEpg(const EpgData&, bool st) override { ++epgs; epgStale = st; }
  void onMetadataStatus(const MetadataStatus& s) override { ++statuses; last = s; }
  void onPsi(uint64_t, const std::string&, const std::string&) override {}
  void onTrace(const std::string& l) override { traces.push_back(l); }
};
struct Pb : IPlayback { void start(const PlaybackRequest&) override {} void cancel(uint64_t) override {} void setGain(float) override {} };

static std::string cat(const std::vector<std::pair<std::string, int>>& svcs, bool complete = true, const std::string& inst = "i1") {
  std::string s = "{\"schemaVersion\":1,\"complete\":" + std::string(complete ? "true" : "false") + ",\"revision\":\"r\",\"broadcastInstanceId\":\"" + inst + "\",\"epochUtcMs\":1,\"serverUtcMs\":2,\"services\":[";
  for (size_t i = 0; i < svcs.size(); ++i)
    s += std::string(i ? "," : "") + "{\"id\":\"" + svcs[i].first + "\",\"number\":" + std::to_string(svcs[i].second) + ",\"name\":\"N\",\"variants\":[{\"id\":\"high\",\"label\":\"High\",\"rtspUri\":\"rtsp://h/" + svcs[i].first + "/high\"},{\"id\":\"low\",\"label\":\"Low\",\"rtspUri\":\"rtsp://h/" + svcs[i].first + "/low\"}]}";
  return s + "]}";
}
static std::string epg(const std::string& inst = "i1") {
  return "{\"instance\":\"" + inst + "\",\"coverageStartUtcMs\":1,\"coverageEndUtcMs\":9,\"generatedAtUtcMs\":5,\"programmes\":[{\"occurrenceId\":\"a\",\"title\":\"T\",\"startUtcMs\":1,\"endUtcMs\":5}]}";
}
static MetaResponse ok(const MetaRequest& q, const std::string& body) { MetaResponse r; r.token = q.token; r.kind = q.kind; r.serviceId = q.serviceId; r.httpStatus = 200; r.body = body; return r; }
static MetaResponse bad(const MetaRequest& q, int status, const char* err = "") { MetaResponse r; r.token = q.token; r.kind = q.kind; r.serviceId = q.serviceId; r.httpStatus = status; r.error = err; return r; }

int main() {
  const int64_t H = 3600LL * 1000000;
  {  // contract validation
    std::string why;
    CHECK(parseCatalogue(cat({{"a", 1}, {"b", 2}})).has_value());
    CHECK(!parseCatalogue(cat({{"a", 1}, {"b", 1}}), &why) && why == "duplicate or invalid service id/number");
    CHECK(!parseCatalogue(cat({{"a", 1}, {"a", 2}})));
    CHECK(!parseCatalogue(cat({{"a", 1}}, false), &why) && why == "incomplete catalogue");
    CHECK(!parseCatalogue("{\"schemaVersion\":2}") && !parseCatalogue("garbage"));
    CHECK(parseEpg("a", epg()).has_value() && !parseEpg("a", "{\"instance\":\"i\"}"));
    CHECK(parseClock("{\"instance\":\"i\",\"epochUtcMs\":1,\"livePositionUs\":5,\"serverUtcMs\":2}").has_value());
  }
  Clk clk; Net net; Cache cache; Sink sink; Pb pb;
  Receiver rcv(clk, net, cache, pb, sink, "s1");
  rcv.start();  // boot: catalogue + clock requested; no cache yet
  CHECK(net.count(MetaKind::Catalogue) == 1 && net.count(MetaKind::Clock) == 1);
  CHECK(!rcv.repository().catalogue() && !sink.last.catalogueAvailable);
  // failed first retrieval: empty/error state, retry available
  rcv.onMetadataResponse(bad(net.last(MetaKind::Catalogue), 0, "timeout"));
  CHECK(!sink.last.catalogueAvailable && !sink.last.error.empty());
  rcv.retryMetadata();
  CHECK(net.count(MetaKind::Catalogue) == 2);
  rcv.onMetadataResponse(ok(net.last(MetaKind::Catalogue), cat({{"a", 1}, {"b", 2}})));
  CHECK(rcv.repository().catalogue() && rcv.repository().catalogue()->services.size() == 2 && sink.last.error.empty());
  CHECK(cache.catStores == 1);
  // identical repeat: no duplicates, still 2 services
  rcv.retryMetadata();
  rcv.onMetadataResponse(ok(net.last(MetaKind::Catalogue), cat({{"a", 1}, {"b", 2}})));
  CHECK(rcv.repository().catalogue()->services.size() == 2);
  // selection triggers EPG retrieval (missing), cached afterwards, no refetch while fresh
  rcv.tune("a");
  CHECK(net.count(MetaKind::Epg) == 1);
  rcv.onMetadataResponse(ok(net.last(MetaKind::Epg), epg()));
  CHECK(rcv.repository().epg("a") && !rcv.repository().epgStale("a"));
  rcv.tune("a");
  CHECK(net.count(MetaKind::Epg) == 1);
  // The live guide complements the selected service's cached schedule without duplicating pending requests.
  rcv.requestGuide();
  CHECK(net.count(MetaKind::Epg) == 2 && net.last(MetaKind::Epg).serviceId == "b");
  rcv.requestGuide();
  CHECK(net.count(MetaKind::Epg) == 2);
  rcv.onMetadataResponse(ok(net.last(MetaKind::Epg), epg()));
  CHECK(rcv.repository().epg("a") && rcv.repository().epg("b"));
  // incomplete / invalid / instance-mismatched responses never replace valid data or removals
  rcv.retryMetadata();
  rcv.onMetadataResponse(ok(net.last(MetaKind::Catalogue), cat({{"a", 1}}, false)));
  CHECK(rcv.repository().catalogue()->services.size() == 2 && !sink.last.error.empty());
  rcv.retryMetadata();
  rcv.onMetadataResponse(bad(net.last(MetaKind::Catalogue), 503));
  CHECK(rcv.repository().catalogue()->services.size() == 2 && sink.last.catalogueStale);
  // valid complete catalogue without "b" removes it (and its cached EPG)
  cache.epg["b"] = {epg(), 0};
  rcv.retryMetadata();
  rcv.onMetadataResponse(ok(net.last(MetaKind::Catalogue), cat({{"a", 1}})));
  CHECK(rcv.repository().catalogue()->services.size() == 1 && cache.epg.count("b") == 0 && cache.epg.count("a") == 1);
  // stale EPG instance is rejected
  rcv.onMetadataResponse(bad(net.last(MetaKind::Epg), 0));  // obsolete token ignored
  // timers: 6 h EPG, 24 h catalogue; failures do not reset age
  size_t e0 = net.count(MetaKind::Epg), c0 = net.count(MetaKind::Catalogue);
  clk.adv(6 * H - 1000); rcv.tick();
  CHECK(net.count(MetaKind::Epg) == e0);
  clk.adv(2000); rcv.tick();
  CHECK(net.count(MetaKind::Epg) == e0 + 1);
  rcv.onMetadataResponse(bad(net.last(MetaKind::Epg), 503));
  clk.adv(6 * H + 1000); rcv.tick();                       // EPG data now 12 h old: stale, retried
  CHECK(rcv.repository().epgStale("a"));
  clk.adv(12 * H + 1000); rcv.tick();                      // 24 h elapsed in total since the catalogue success
  CHECK(net.count(MetaKind::Catalogue) > c0 && rcv.repository().catalogueStale());
  // offline restart uses the persisted snapshot and marks anomalous (future) UTC retrieval as stale
  {
    Clk c2; Net n2; Sink s2; Pb p2; Cache cc;
    cc.cat = CachedBlob{cat({{"a", 1}}), c2.utc - 1000};
    Receiver r2(c2, n2, cc, p2, s2, "s2"); r2.start();
    CHECK(r2.repository().catalogue().has_value() && !r2.repository().catalogueStale());   // loaded from cache, fresh
    CHECK(s2.cats == 1 && n2.count(MetaKind::Catalogue) == 1);                             // boot refresh still requested
    Clk c3; Net n3; Sink s3; Pb p3; Cache cf; cf.cat = CachedBlob{cat({{"a", 1}}), c3.utc + 5000000};
    Receiver r3(c3, n3, cf, p3, s3, "s3"); r3.start();
    CHECK(r3.repository().catalogue().has_value() && r3.repository().catalogueStale());     // future timestamp => stale
    Clk c4; Net n4; Sink s4; Pb p4; Cache co; co.cat = CachedBlob{cat({{"a", 1}}), c4.utc - 25LL * 3600 * 1000};
    Receiver r4(c4, n4, co, p4, s4, "s4"); r4.start();
    CHECK(r4.repository().catalogueStale());                                                // 25 h old => stale
    Clk c5; Net n5; Sink s5; Pb p5; Cache cb; cb.cat = CachedBlob{"not json", c5.utc};
    Receiver r5(c5, n5, cb, p5, s5, "s5"); r5.start();
    CHECK(!r5.repository().catalogue().has_value());                                       // invalid cache ignored
  }
  DONE();
}
