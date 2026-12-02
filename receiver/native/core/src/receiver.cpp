#include "m14/receiver.hpp"

#include <sstream>

namespace m14 {

// Forwards repository events to the outer sink and keeps the controller's catalogue in sync.
struct Receiver::RepoSink : IEventSink {
  Receiver& r;
  explicit RepoSink(Receiver& rr) : r(rr) {}
  void onPlayback(const Snapshot& s, float v, bool m) override { r.sink_.onPlayback(s, v, m); }
  void onCatalogue(const CatalogueData& c, const MetadataStatus& st) override { r.sink_.onCatalogue(c, st); r.onCatalogueChanged(); }
  void onEpg(const EpgData& e, bool stale) override { r.sink_.onEpg(e, stale); }
  void onMetadataStatus(const MetadataStatus& st) override { r.sink_.onMetadataStatus(st); }
  void onPsi(uint64_t g, const std::string& q, const std::string& j) override { r.sink_.onPsi(g, q, j); }
  void onTrace(const std::string& l) override { r.sink_.onTrace(l); }
};

// Resolves the RTSP base for (service, quality) from the validated catalogue before dispatching to the platform.
struct Receiver::ResolvingPlayback : IPlayback {
  Receiver& r;
  explicit ResolvingPlayback(Receiver& rr) : r(rr) {}
  void start(const PlaybackRequest& req) override {
    PlaybackRequest q = req;
    const char* want = req.quality == Quality::High ? "high" : "low";
    if (r.repo_->catalogue())
      for (auto& s : r.repo_->catalogue()->services)
        if (s.id == req.service) for (auto& v : s.variants) if (v.id == want) q.rtspBase = v.rtspUri;
    r.trace("dispatch", req.generation, "req=" + req.requestId + " svc=" + req.service + " q=" + want +
            (req.mode == Mode::Live ? " live" : " at=" + std::to_string(req.targetUs.value_or(0))));
    if (q.rtspBase.empty()) { r.trace("error", req.generation, "no rtsp base for variant"); r.ctl_->onFailed(req.generation, ErrorCode::RtspRejected); return; }
    r.pb_.start(q);
  }
  void cancel(uint64_t g) override { r.trace("cleanup", g, "cancel"); r.pb_.cancel(g); }
  void setGain(float g) override { r.pb_.setGain(g); }
};

Receiver::Receiver(IWallClock& c, IMetadataClient& n, ICache& ca, IPlayback& p, IEventSink& s, std::string token)
    : clock_(c), net_(n), sink_(s), pb_(p), token_(std::move(token)) {
  repoSink_ = std::make_unique<RepoSink>(*this);
  resolving_ = std::make_unique<ResolvingPlayback>(*this);
  repo_ = std::make_unique<ServiceRepository>(c, n, ca, *repoSink_);
  ctl_ = std::make_unique<Controller>(c, *resolving_, "pending." + token_);
}
Receiver::~Receiver() = default;

void Receiver::trace(const char* ev, uint64_t gen, const std::string& extra) {
  std::ostringstream o;
  o << "TRACE t_us=" << clock_.nowUs() << " gen=" << gen << " ev=" << ev;
  if (!extra.empty()) o << " " << extra;
  sink_.onTrace(o.str());
}

void Receiver::start() {
  repo_->start();
  sampleClock();
  applyGain();
  publish(true);
}

void Receiver::release() {
  if (released_) return;
  released_ = true;
  ctl_->release();
  trace("cleanup", ctl_->snapshot().generation, "release");
  publish(true);
}

void Receiver::onCatalogueChanged() {
  auto& c = repo_->catalogue();
  if (!c) return;
  std::vector<ServiceEntry> entries;
  for (auto& s : c->services) entries.push_back({s.id, s.number});
  const bool newInstance = !instance_.empty() && instance_ != c->instance;
  ctl_->setCatalogue(entries);
  instance_ = c->instance;
  revision_ = c->revision;
  ctl_->setRequestNamespace(instance_ + "." + token_, instance_);
  if (newInstance) {  // the broadcast restarted: old anchors/mappings are invalid
    trace("instance_change", ctl_->snapshot().generation, "instance=" + instance_);
    ctl_->clearLiveAnchor();
    haveValidClock_ = false;
    auto snap = ctl_->snapshot();
    if (snap.active) ctl_->zapService(*snap.active);  // re-tune on the new instance (live)
  }
}

void Receiver::applyGain() { pb_.setGain(muted_ ? 0.f : volume_ * framework_); }
void Receiver::setVolume(float v) { volume_ = v < 0 ? 0 : v > 1 ? 1 : v; applyGain(); publish(true); }
void Receiver::setMuted(bool m) { muted_ = m; applyGain(); publish(true); }
void Receiver::setFrameworkGain(float g) { framework_ = g < 0 ? 0 : g > 1 ? 1 : g; applyGain(); }

void Receiver::tune(const std::string& id) {
  trace("command", ctl_->snapshot().generation, "kind=tune svc=" + id);
  ctl_->zapService(id);
  repo_->setSelectedService(id);  // EPG retrieval when missing/stale
  publish(true);
}
void Receiver::rewind(int64_t n) { trace("command", ctl_->snapshot().generation, "kind=rewind steps=" + std::to_string(n)); ctl_->rewind(n); publish(true); }
void Receiver::selectQuality(Quality q) { trace("command", ctl_->snapshot().generation, std::string("kind=quality q=") + (q == Quality::High ? "high" : "low")); ctl_->selectQuality(q); publish(true); }
void Receiver::goLive() { trace("command", ctl_->snapshot().generation, "kind=golive"); ctl_->goLive(); publish(true); }
void Receiver::setSurfaceAvailable(bool a) { ctl_->setSurfaceAvailable(a); publish(true); }
void Receiver::retryMetadata() { repo_->retry(); }
void Receiver::requestGuide() { repo_->requestGuide(); }

void Receiver::sampleClock() {
  if (clockToken_) net_.cancel(clockToken_);
  clockToken_ = nextClockToken_++;
  lastClockReqMono_ = clock_.nowUs();
  net_.fetch({clockToken_, MetaKind::Clock, "", ServiceRepository::kDeadlineMs});
}

void Receiver::onMetadataResponse(const MetaResponse& r) {
  if (released_) return;
  if (r.kind != MetaKind::Clock) { repo_->onResponse(r); publish(true); return; }
  if (r.token != clockToken_) return;  // obsolete
  clockToken_ = 0;
  if (r.httpStatus != 200) { trace("clock", 0, "failed " + (r.httpStatus ? std::to_string(r.httpStatus) : r.error)); return; }
  auto s = parseClock(r.body);
  const int64_t rtt = r.receivedMonoUs - r.sentMonoUs;
  if (!s) { trace("clock", 0, "invalid sample"); return; }
  if (rtt > kMaxClockRttUs) { trace("clock", 0, "rejected rtt_us=" + std::to_string(rtt)); return; }
  if (!instance_.empty() && s->instance != instance_) {  // stale or new instance: never mix timelines
    trace("clock", 0, "rejected instance mismatch " + s->instance);
    ctl_->clearLiveAnchor(); haveValidClock_ = false;
    repo_->retry();  // learn the new instance via the catalogue
    return;
  }
  // The server sampled the live position at the midpoint of request/response; uncertainty is rtt/2.
  ctl_->setLiveAnchor(s->livePositionUs, (r.sentMonoUs + r.receivedMonoUs) / 2);
  haveValidClock_ = true;
  trace("clock", 0, "live_us=" + std::to_string(s->livePositionUs) + " uncertainty_us=" + std::to_string(rtt / 2));
}

void Receiver::onRendered(uint64_t g, int64_t c) {
  if (released_) return;
  ctl_->onRendered(g, c);
  trace("render", g, "content_us=" + std::to_string(c));
  publish(true);
}
void Receiver::onSample(uint64_t g, int64_t c) {
  if (released_) return;
  const int64_t now = clock_.nowUs();
  // Continuity instrumentation (TR-34, NFR-21): a gap between presented-position samples above 3 s is recorded.
  if (lastSampleMono_ && g == lastSampleGen_ && now - lastSampleMono_ > 3000000) trace("stall", g, "gap_us=" + std::to_string(now - lastSampleMono_));
  if (now - lastPositionTraceMono_ >= 10000000) { lastPositionTraceMono_ = now; trace("position", g, "content_us=" + std::to_string(c)); }
  lastSampleMono_ = now; lastSampleGen_ = g;
  ctl_->onPresentedSample(g, c);
}
void Receiver::onFailed(uint64_t g, ErrorCode code) {
  if (released_) return;
  trace("error", g, "code=" + std::to_string(int(code)));
  ctl_->onFailed(g, code);
  publish(true);
}
void Receiver::onPsi(uint64_t g, const PsiResult& r) {
  if (released_ || g != ctl_->snapshot().generation) return;  // stale generation evidence is dropped
  trace("parser_complete", g);
  sink_.onPsi(g, "", r.toJson());
}

void Receiver::tick() {
  if (released_) return;
  const int64_t now = clock_.nowUs();
  ctl_->tick();
  repo_->tick();
  const int64_t period = haveValidClock_ ? kClockPeriodUs : kClockRetryUs;
  if (now - lastClockReqMono_ >= period && !clockToken_) sampleClock();
  publish(false);
}

void Receiver::publish(bool force) {
  Snapshot s = ctl_->snapshot();
  std::ostringstream k;
  k << int(s.state) << '|' << s.generation << '|' << (s.active ? *s.active : "") << '|' << (s.quality ? int(*s.quality) : -1) << '|'
    << int(s.mode) << '|' << int(s.error) << '|' << int(s.notice) << '|' << s.noticeSeq << '|' << s.desiredService << '|' << volume_ << '|' << muted_;
  const int64_t now = clock_.nowUs();
  const std::string key = k.str();
  const bool changed = key != lastKey_;
  if (!force && !changed && now - lastPublishMono_ < 500000) return;
  lastKey_ = key; lastPublishMono_ = now;
  sink_.onPlayback(s, volume_, muted_);
}

}  // namespace m14
