// Platform adapters: SQLite cache transactions and libcurl client deadline/cancel semantics (TR-15, NFR-08).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include "check.hpp"
#include "curl_client.hpp"
#include "http_get.hpp"
#include "sqlite_cache.hpp"
using namespace m14;
using Clk = std::chrono::steady_clock;

struct MonoClock : IClock { int64_t nowUs() const override { return std::chrono::duration_cast<std::chrono::microseconds>(Clk::now().time_since_epoch()).count(); } };

// Minimal local HTTP server: /ok -> 200 JSON, /missing -> 404, /hang -> never answers.
struct Srv {
  int fd = -1, port = 0; std::atomic<bool> stop{false}; std::thread th;
  Srv() {
    fd = socket(AF_INET, SOCK_STREAM, 0); int one = 1; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = 0; bind(fd, (sockaddr*)&a, sizeof a); listen(fd, 8);
    socklen_t l = sizeof a; getsockname(fd, (sockaddr*)&a, &l); port = ntohs(a.sin_port);
    th = std::thread([this] {
      while (!stop) {
        timeval tv{0, 100000}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        int c = accept(fd, nullptr, nullptr); if (c < 0) continue;
        char b[1024]; ssize_t n = read(c, b, sizeof b - 1); if (n <= 0) { close(c); continue; } b[n] = 0;
        std::string req(b);
        if (req.find("GET /hang") == 0) { std::thread([this, c] { for (int i = 0; i < 40 && !stop; ++i) usleep(50000); close(c); }).detach(); continue; }
        bool ok = req.find("GET /ok") == 0;
        std::string body = ok ? "{\"a\":1}" : "{\"code\":\"x\"}";
        std::string r = std::string("HTTP/1.1 ") + (ok ? "200 OK" : "404 Not Found") + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        (void)!write(c, r.data(), r.size()); close(c);
      }
    });
  }
  ~Srv() { stop = true; th.join(); close(fd); }
};
static int64_t ms(Clk::time_point a) { return std::chrono::duration_cast<std::chrono::milliseconds>(Clk::now() - a).count(); }

int main() {
  {  // SQLite: transactional replace, per-service EPG, drop, persistence across reopen
    const char* path = "test_cache.sqlite3"; std::remove(path);
    {
      SqliteCache c(path); CHECK(c.ok());
      CHECK(!c.loadCatalogue() && !c.loadEpg("a"));
      CHECK(c.storeCatalogue({"{\"v\":1}", 111}) && c.storeCatalogue({"{\"v\":2}", 222}));
      auto cat = c.loadCatalogue(); CHECK(cat && cat->json == "{\"v\":2}" && cat->retrievedUtcMs == 222);  // replaced, single row
      CHECK(c.storeEpg("a", {"A", 1}) && c.storeEpg("b", {"B", 2}) && c.storeEpg("a", {"A2", 3}));
      CHECK(c.loadEpg("a")->json == "A2" && c.loadEpg("b")->retrievedUtcMs == 2);
      CHECK(c.dropEpgExcept({"b"}) && !c.loadEpg("a") && c.loadEpg("b"));
    }
    { SqliteCache c(path); auto cat = c.loadCatalogue(); CHECK(cat && cat->json == "{\"v\":2}" && c.loadEpg("b"));  // survives restart
      CHECK(!SqliteCache("/nonexistent_dir/x.db").ok()); }
    std::remove(path);
  }
  {  // libcurl: 200/404, deadline, cancel, async client with obsolete-request dropping
    Srv srv; const std::string base = "http://127.0.0.1:" + std::to_string(srv.port);
    auto h = httpGet(base + "/ok", 2000); CHECK(h.status == 200 && h.body == "{\"a\":1}");
    h = httpGet(base + "/missing", 2000); CHECK(h.status == 404);
    auto t0 = Clk::now(); h = httpGet(base + "/hang", 400); CHECK(h.status == 0 && h.error == "timeout" && ms(t0) < 900);   // total deadline honoured
    t0 = Clk::now(); h = httpGet("http://127.0.0.1:1/x", 500); CHECK(h.status == 0 && ms(t0) < 900);                         // refused/unreachable
    std::atomic<bool> cancel{false}; std::thread c([&] { usleep(150000); cancel = true; });
    t0 = Clk::now(); h = httpGet(base + "/hang", 5000, &cancel); c.join(); CHECK(h.error == "cancelled" && ms(t0) < 1000);   // cancelled promptly
    MonoClock clk; std::mutex m; std::vector<MetaResponse> got;
    {
      CurlMetadataClient cl(base, clk, [&](const MetaResponse& r) { std::lock_guard<std::mutex> l(m); got.push_back(r); });
      cl.fetch({1, MetaKind::Clock, "", 2000});                                         // GET /v1/clock -> 404 on this server
      cl.fetch({2, MetaKind::Catalogue, "", 300});                                       // /v1/services -> 404
      cl.cancel(2);                                                                      // obsolete: must never be delivered
      for (int i = 0; i < 100; ++i) { { std::lock_guard<std::mutex> l(m); if (!got.empty()) break; } usleep(20000); }
      usleep(300000);
    }
    std::lock_guard<std::mutex> l(m);
    CHECK(got.size() == 1 && got[0].token == 1 && got[0].httpStatus == 404 && got[0].receivedMonoUs >= got[0].sentMonoUs);
  }
  DONE();
}
