#include "session_runtime.hpp"

#include <chrono>

#include "curl_client.hpp"
#include "sqlite_cache.hpp"

namespace m14 {

struct SessionRuntime::WallClock : IWallClock {
  int64_t nowUs() const override { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
  int64_t utcMs() const override { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
};

SessionRuntime::SessionRuntime(SessionConfig cfg, IEventSink& sink) : sink_(sink) {
  clock_ = std::make_unique<WallClock>();
  cache_ = std::make_unique<SqliteCache>(cfg.dbPath);
  net_ = std::make_unique<CurlMetadataClient>(cfg.metadataBase, *clock_, [this](const MetaResponse& r) {
    post([this, r] { rcv_->onMetadataResponse(r); });
  });
  PlaybackEvents& events = *this;
  pb_ = std::make_unique<GstPlayback>(cfg.gst, events);
  rcv_ = std::make_unique<Receiver>(*clock_, *net_, *cache_, *pb_, sink_, cfg.sessionToken);
  th_ = std::thread([this] { run(); });
  post([this] { rcv_->start(); });
}

SessionRuntime::~SessionRuntime() {
  post([this] { rcv_->release(); });
  { std::lock_guard<std::mutex> l(mx_); stop_ = true; }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
  pb_.reset();    // tears the pipeline down (TEARDOWN) after the receiver released
  net_.reset();
  rcv_.reset();
}

void SessionRuntime::post(std::function<void()> f) {
  { std::lock_guard<std::mutex> l(mx_); if (stop_) return; q_.push_back(std::move(f)); }
  cv_.notify_one();
}

void SessionRuntime::run() {
  for (;;) {
    std::function<void()> f;
    {
      std::unique_lock<std::mutex> l(mx_);
      cv_.wait_for(l, std::chrono::milliseconds(50), [this] { return stop_ || !q_.empty(); });
      if (!q_.empty()) { f = std::move(q_.front()); q_.pop_front(); }
      else if (stop_) return;
    }
    if (f) f();
    rcv_->tick();
  }
}

void SessionRuntime::tune(const std::string& id) { post([this, id] { rcv_->tune(id); }); }
void SessionRuntime::rewind(int n) { post([this, n] { rcv_->rewind(n); }); }
void SessionRuntime::selectQuality(Quality q) { post([this, q] { rcv_->selectQuality(q); }); }
void SessionRuntime::goLive() { post([this] { rcv_->goLive(); }); }
void SessionRuntime::setVolume(float v) { post([this, v] { rcv_->setVolume(v); }); }
void SessionRuntime::setMuted(bool m) { post([this, m] { rcv_->setMuted(m); }); }
void SessionRuntime::setFrameworkGain(float g) { post([this, g] { rcv_->setFrameworkGain(g); }); }
void SessionRuntime::setSurfaceAvailable(bool a) { post([this, a] { rcv_->setSurfaceAvailable(a); }); }
void SessionRuntime::setWindowHandle(uintptr_t h) { pb_->setWindowHandle(h); }
void SessionRuntime::retryMetadata() { post([this] { rcv_->retryMetadata(); }); }
void SessionRuntime::requestGuide() { post([this] { rcv_->requestGuide(); }); }

void SessionRuntime::onRendered(uint64_t g, int64_t c) { post([this, g, c] { rcv_->onRendered(g, c); }); }
void SessionRuntime::onSample(uint64_t g, int64_t c) { post([this, g, c] { rcv_->onSample(g, c); }); }
void SessionRuntime::onFailed(uint64_t g, ErrorCode code, const std::string& why) {
  sink_.onTrace("TRACE gen=" + std::to_string(g) + " ev=playback_failure why=" + why);
  post([this, g, code] { rcv_->onFailed(g, code); });
}
void SessionRuntime::onPsi(uint64_t g, const PsiResult& r) { post([this, g, r] { rcv_->onPsi(g, r); }); }
void SessionRuntime::onTrace(const std::string& line) { sink_.onTrace(line); }

}  // namespace m14
