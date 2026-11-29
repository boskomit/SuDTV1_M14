#include "m14/controller.hpp"

#include <algorithm>

#include "m14/timeline.hpp"

namespace m14 {

Controller::Controller(IClock& c, IPlayback& p, std::string ns)
    : clock_(c), pb_(p), ns_(std::move(ns)) {}

void Controller::setCatalogue(std::vector<ServiceEntry> s) {
  std::sort(s.begin(), s.end(), [](auto& a, auto& b) { return a.number < b.number; });
  cat_ = std::move(s);
}

void Controller::setLiveAnchor(int64_t liveUs, int64_t at) {
  liveUs_ = liveUs;
  liveAtUs_ = at;
}

int Controller::indexOf(const std::string& id) const {
  for (size_t i = 0; i < cat_.size(); ++i)
    if (cat_[i].id == id) return int(i);
  return -1;
}

std::optional<int64_t> Controller::liveNow() const {
  if (!liveUs_) return std::nullopt;
  const int64_t age = clock_.nowUs() - *liveAtUs_;
  if (age > kAnchorMaxAgeUs) return std::nullopt;  // never fabricate a position from a stale reference
  return *liveUs_ + age;
}

// Presented position = last actually rendered sample extrapolated by the
// steady clock. Never fabricated from anything else.
std::optional<int64_t> Controller::presentedNow() const {
  if (!sampleContentUs_) return std::nullopt;
  return *sampleContentUs_ + (clock_.nowUs() - *sampleAtUs_);
}

Snapshot Controller::snapshot() const {
  Snapshot s;
  s.state = state_;
  s.generation = gen_;
  s.error = error_;
  s.notice = notice_;
  s.noticeSeq = noticeSeq_;
  s.desiredService = desired_;
  if (active_ && (state_ == State::Live || state_ == State::Rewind)) {
    s.active = active_->service;
    s.quality = active_->quality;
    s.mode = active_->mode;
    if (active_->mode == Mode::Rewind) {
      s.presentedUs = presentedNow();
      auto l = liveNow();
      if (s.presentedUs && l) s.delayUs = std::max<int64_t>(0, *l - *s.presentedUs);
    }
  }
  return s;
}

void Controller::initiate(OpKind kind, const std::string& service, Quality q,
                          Mode m, std::optional<int64_t> target,
                          int64_t deadlineUs) {
  if (gen_ > 0) pb_.cancel(gen_);  // stop obsolete delivery before the new one
  ++gen_;
  pendingKind_ = kind;
  pendingService_ = service;
  pendingQuality_ = q;
  pendingMode_ = m;
  pendingTarget_ = target;
  deadlineUs_ = deadlineUs;
  error_ = ErrorCode::None;
  state_ = kind == OpKind::Zap ? State::Starting
         : kind == OpKind::Recovery ? State::Recovering : State::Switching;
  if (!active_) state_ = (kind == OpKind::Recovery) ? State::Recovering : State::Starting;
  log_.push_back({clock_.nowUs(), gen_, kind, service, q, m, target});
  pb_.start({ns_ + "." + std::to_string(gen_), instance_, "", service, q, m, target, gen_});
}

// ---- zapping (latest wins, >=500 ms initiation gap) ----
void Controller::zapNext() {
  if (cat_.empty() || state_ == State::Released) return;
  int i = -1;  // no reference yet: next of "nothing" is the first service
  if (!desired_.empty()) i = indexOf(desired_);
  else if (active_) i = indexOf(active_->service);
  requestZap(cat_[(i + 1) % cat_.size()].id);
}
void Controller::zapPrevious() {
  if (cat_.empty() || state_ == State::Released) return;
  int i = 0;
  if (!desired_.empty()) i = indexOf(desired_);
  else if (active_) i = indexOf(active_->service);
  if (i < 0) i = 0;
  requestZap(cat_[(i + cat_.size() - 1) % cat_.size()].id);
}
void Controller::zapNumber(int n) {
  for (auto& s : cat_)
    if (s.number == n) { requestZap(s.id); return; }
  // invalid: silently ignored, playback uninterrupted
}
void Controller::zapService(const std::string& id) {
  if (indexOf(id) >= 0) requestZap(id);
}

void Controller::requestZap(const std::string& id) {
  if (state_ == State::Released) return;
  desired_ = id;
  const int64_t now = clock_.nowUs();
  if (lastZapInitUs_ && now - *lastZapInitUs_ < kMinZapGapUs) {
    queuedZap_ = id;  // only the latest valid selection is retained
    queuedZapCommandUs_ = now;
    return;
  }
  queuedZap_.reset();
  notice_ = Notice::None;
  lastZapInitUs_ = now;
  previous_ = active_;
  initiate(OpKind::Zap, id, preferred_, Mode::Live, std::nullopt, now + kOpDeadlineUs);
}

// ---- rewind / quality / go live ----
void Controller::rewind(int64_t steps) {
  if (pending() || state_ == State::Released) return;  // blocked during transition
  if (state_ != State::Live && state_ != State::Rewind) return;
  auto p = presentedNow();
  auto live = liveNow();
  if (!p || !live) { notice_ = Notice::TimingUnavailable; ++noticeSeq_; return; }  // never fabricate a position
  auto t = computeRewindTarget(*p, steps, *live);
  notice_ = Notice::None;
  if (t.outcome == RewindOutcome::Invalid) return;
  if (t.outcome == RewindOutcome::NoEarlierContent) {
    notice_ = Notice::NoEarlierContent; ++noticeSeq_;
    return;
  }
  if (t.outcome == RewindOutcome::Clamped) { notice_ = Notice::BoundaryReached; ++noticeSeq_; }
  previous_ = active_;
  if (previous_) previous_->presentedUs = *p;
  initiate(OpKind::Rewind, active_->service, active_->quality, Mode::Rewind,
           t.effectiveUs, clock_.nowUs() + kOpDeadlineUs);
}

void Controller::selectQuality(Quality q) {
  if (pending() || state_ == State::Released) return;
  if (state_ != State::Live && state_ != State::Rewind) return;
  if (q == active_->quality) return;  // same quality: no-op
  previous_ = active_;
  if (active_->mode == Mode::Live) {
    initiate(OpKind::Quality, active_->service, q, Mode::Live, std::nullopt,
             clock_.nowUs() + kOpDeadlineUs);
  } else {
    auto p = presentedNow();
    if (!p) return;
    previous_->presentedUs = *p;
    initiate(OpKind::Quality, active_->service, q, Mode::Rewind, *p,
             clock_.nowUs() + kOpDeadlineUs);
  }
}

void Controller::goLive() {
  if (state_ == State::Released || !active_) return;
  if (pendingKind_ == OpKind::Zap) return;           // not applicable during zap
  if (state_ == State::Live) return;                 // stable live: no-op
  if (state_ == State::Starting) return;
  // Rewind, Unavailable, or pending rewind/quality/recovery: supersede.
  previous_ = active_;
  initiate(OpKind::GoLive, active_->service, active_->quality, Mode::Live,
           std::nullopt, clock_.nowUs() + kOpDeadlineUs);
}

// ---- events ----
void Controller::onPresentedSample(uint64_t g, int64_t contentUs) {
  if (g != gen_ || state_ == State::Released) return;
  sampleContentUs_ = contentUs;
  sampleAtUs_ = clock_.nowUs();
  lastMediaUs_ = clock_.nowUs();
}

void Controller::onRendered(uint64_t g, int64_t contentUs) {
  if (g != gen_ || !pending() || state_ == State::Released) return;  // stale
  if (!surface_) return;  // no presentation surface: success must not be declared (TR-07)
  active_ = Stable{pendingService_, pendingQuality_, pendingMode_, contentUs};
  preferred_ = pendingQuality_;
  state_ = pendingMode_ == Mode::Live ? State::Live : State::Rewind;
  pendingKind_ = OpKind::None;
  restoring_ = false;
  sampleContentUs_ = contentUs;
  sampleAtUs_ = clock_.nowUs();
  lastMediaUs_ = clock_.nowUs();
  if (queuedZap_ == std::optional<std::string>(pendingService_)) queuedZap_.reset();
}

void Controller::fail(ErrorCode e) {
  pb_.cancel(gen_);
  ++gen_;  // invalidate before anything else: late events are now stale
  pendingKind_ = OpKind::None;
  error_ = e;
  state_ = State::Unavailable;
}

// One restoration attempt of the previous stable playback (live: current edge,
// rewind: previous historical position), bounded by its own 10 s deadline.
void Controller::attemptRestore(ErrorCode cause) {
  const bool canRestore = !restoring_ && previous_.has_value();
  pb_.cancel(gen_);
  ++gen_;
  pendingKind_ = OpKind::None;
  if (!canRestore) { error_ = cause; state_ = State::Unavailable; return; }
  restoring_ = true;
  Stable prev = *previous_;
  active_ = prev;
  error_ = cause;  // communicated even if restore succeeds
  std::optional<int64_t> target;
  if (prev.mode == Mode::Rewind) target = prev.presentedUs;
  state_ = State::Recovering;
  pendingKind_ = OpKind::Recovery;
  pendingService_ = prev.service;
  pendingQuality_ = prev.quality;
  pendingMode_ = prev.mode;
  pendingTarget_ = target;
  deadlineUs_ = clock_.nowUs() + kOpDeadlineUs;
  log_.push_back({clock_.nowUs(), gen_, OpKind::Recovery, prev.service, prev.quality, prev.mode, target});
  pb_.start({ns_ + "." + std::to_string(gen_), instance_, "", prev.service, prev.quality, prev.mode, target, gen_});
}

void Controller::onFailed(uint64_t g, ErrorCode code) {
  if (g != gen_ || state_ == State::Released) return;
  if (!pending()) return;
  if (pendingKind_ == OpKind::Recovery) { restoring_ = false; fail(ErrorCode::RestoreFailed); return; }
  previous_ ? attemptRestore(code) : fail(code);
}

void Controller::setSurfaceAvailable(bool available) {
  if (available == surface_ || state_ == State::Released) { surface_ = available; return; }
  surface_ = available;
  if (!available) {
    // Stop presentation, cancel pending success, preserve the mode for reattach.
    if (state_ == State::Live || state_ == State::Rewind) {
      Stable cur = *active_;
      if (cur.mode == Mode::Rewind) { auto p = presentedNow(); if (p) cur.presentedUs = *p; }
      suspended_ = cur;
    } else if (pending() && previous_) suspended_ = previous_;
    else if (pending()) suspended_ = Stable{pendingService_, pendingQuality_, pendingMode_, pendingTarget_.value_or(0)};
    pb_.cancel(gen_); ++gen_;
    pendingKind_ = OpKind::None; state_ = State::Idle;
  } else if (suspended_) {
    Stable s = *suspended_; suspended_.reset();
    previous_ = s; active_ = s;
    initiate(OpKind::Recovery, s.service, s.quality, s.mode,
             s.mode == Mode::Rewind ? std::optional<int64_t>(s.presentedUs) : std::nullopt, clock_.nowUs() + kOpDeadlineUs);
    restoring_ = true;
  }
}

void Controller::onMediaLost(uint64_t g) {
  if (g != gen_ || state_ == State::Released) return;
  if (state_ != State::Live && state_ != State::Rewind) return;
  Stable cur = *active_;
  if (cur.mode == Mode::Rewind) { auto p = presentedNow(); if (p) cur.presentedUs = *p; }
  previous_ = cur;
  restoring_ = false;
  attemptRestore(ErrorCode::MediaLost);
}

void Controller::release() {
  if (state_ == State::Released) return;
  pb_.cancel(gen_);
  ++gen_;
  pendingKind_ = OpKind::None;
  queuedZap_.reset();
  state_ = State::Released;
}

void Controller::tick() {
  if (state_ == State::Released) return;
  const int64_t now = clock_.nowUs();
  // Deadline of a pending operation (includes rate-limit wait for zaps).
  if (pending() && now >= deadlineUs_) {
    if (pendingKind_ == OpKind::Recovery) { restoring_ = false; fail(ErrorCode::RestoreFailed); }
    else if (previous_) attemptRestore(ErrorCode::Timeout);
    else fail(ErrorCode::Timeout);
    return;
  }
  // Media-loss watchdog: no usable media sample for 5 s in stable playback.
  if ((state_ == State::Live || state_ == State::Rewind) && now - lastMediaUs_ >= kMediaLossUs && lastMediaUs_ > 0) {
    onMediaLost(gen_);
    return;
  }
  // Rate-limit expiry: initiate only the latest desired selection.
  if (queuedZap_ && lastZapInitUs_ && now - *lastZapInitUs_ >= kMinZapGapUs) {
    std::string id = *queuedZap_;
    const int64_t cmdUs = queuedZapCommandUs_;  // deadline counts from the command
    queuedZap_.reset();
    notice_ = Notice::None;
    lastZapInitUs_ = now;
    previous_ = active_;
    initiate(OpKind::Zap, id, preferred_, Mode::Live, std::nullopt, cmdUs + kOpDeadlineUs);
  }
}

}  // namespace m14
