// Line-protocol host harness around SessionRuntime (same runtime as Android). Reads commands from stdin and prints
// timestamped snapshots/traces so an external script can drive fault, stability and continuity scenarios.
//   commands: tune <svc> | rewind <n> | quality high|low | golive | volume <0..1> | mute 0|1 | surface 0|1 | retry | quit
//   usage: host_cli <metadataBase> <rtspPortUnused> [dbPath]
#include <chrono>
#include <cstdio>
#include <iostream>
#include <unistd.h>
#include <mutex>
#include <sstream>
#include "session_runtime.hpp"
using namespace m14;
using Clk = std::chrono::steady_clock;
static Clk::time_point T0 = Clk::now();
static long ms() { return long(std::chrono::duration_cast<std::chrono::milliseconds>(Clk::now() - T0).count()); }
static std::mutex om;
template <class... A> static void out(const char* f, A... a) { std::lock_guard<std::mutex> l(om); std::printf(f, a...); std::printf("\n"); std::fflush(stdout); }
static const char* sn(State s) { static const char* n[] = {"idle","starting","live","rewind","switching","recovering","unavailable","released"}; return n[int(s)]; }

struct Sink : IEventSink {
  std::string last;
  void onPlayback(const Snapshot& s, float, bool) override {
    char b[400]; std::snprintf(b, sizeof b, "state=%s gen=%llu mode=%s q=%s err=%d notice=%d active=%s delay_us=%lld presented_us=%lld", sn(s.state), (unsigned long long)s.generation,
      s.mode == Mode::Live ? "live" : "rewind", s.quality ? (*s.quality == Quality::High ? "high" : "low") : "-", int(s.error), int(s.notice), s.active ? s.active->c_str() : "-",
      (long long)(s.delayUs ? *s.delayUs : -1), (long long)(s.presentedUs ? *s.presentedUs : -1));
    std::string k = b; k = k.substr(0, k.find(" delay_us"));
    if (k != last) { last = k; out("SNAP t=%ld %s", ms(), b); }
  }
  void onCatalogue(const CatalogueData& c, const MetadataStatus& st) override { out("CAT t=%ld services=%zu stale=%d", ms(), c.services.size(), int(st.catalogueStale)); }
  void onEpg(const EpgData& e, bool st) override { out("EPG t=%ld svc=%s programmes=%zu stale=%d", ms(), e.serviceId.c_str(), e.programmes.size(), int(st)); }
  void onMetadataStatus(const MetadataStatus& s) override { out("META t=%ld available=%d stale=%d error=\"%s\"", ms(), int(s.catalogueAvailable), int(s.catalogueStale), s.error.c_str()); }
  void onPsi(uint64_t g, const std::string&, const std::string& j) override { out("PSI t=%ld gen=%llu %s", ms(), (unsigned long long)g, j.c_str()); }
  void onTrace(const std::string& l) override { out("TRACE t=%ld %s", ms(), l.c_str()); }
};

int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: host_cli <metadataBase> [dbPath]\n"); return 1; }
  Sink sink; SessionConfig cfg;
  cfg.metadataBase = argv[1]; cfg.dbPath = argc > 2 ? argv[2] : ":memory:"; cfg.sessionToken = "cli" + std::to_string(ms() + getpid() % 1000);
  cfg.gst.anchorBase = cfg.metadataBase; cfg.gst.fakeSinks = true; cfg.gst.preferMediaCodec = false;
  { // metadata may be unreachable at start; anchor base follows the metadata base
    SessionRuntime rt(cfg, sink);
    out("READY t=%ld", ms());
    std::string line;
    while (std::getline(std::cin, line)) {
      std::istringstream is(line); std::string c; is >> c;
      if (c == "tune") { std::string s; is >> s; rt.tune(s); }
      else if (c == "rewind") { int n = 1; is >> n; rt.rewind(n); }
      else if (c == "quality") { std::string q; is >> q; rt.selectQuality(q == "low" ? Quality::Low : Quality::High); }
      else if (c == "golive") rt.goLive();
      else if (c == "volume") { float v = 0; is >> v; rt.setVolume(v); }
      else if (c == "mute") { int m = 0; is >> m; rt.setMuted(m); }
      else if (c == "surface") { int a = 1; is >> a; rt.setSurfaceAvailable(a); }
      else if (c == "retry") rt.retryMetadata();
      else if (c == "quit") break;
      out("ACK t=%ld %s", ms(), line.c_str());
    }
  }
  out("BYE t=%ld", ms());
  return 0;
}
