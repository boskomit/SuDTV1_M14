#include "m14/psi_worker.hpp"

namespace m14 {

PsiWorker::PsiWorker(uint64_t g, std::string req, std::string svc, std::string q, size_t maxBytes, ResultFn cb)
    : generation_(g), maxBytes_(maxBytes), cb_(std::move(cb)), asm_(g) {
  asm_.setContext(std::move(req), std::move(svc), std::move(q));
  th_ = std::thread([this] { run(); });
}

PsiWorker::~PsiWorker() { stop(); }

void PsiWorker::stop() {
  { std::lock_guard<std::mutex> l(mx_); stop_ = true; }
  cv_.notify_all();
  if (th_.joinable() && std::this_thread::get_id() != th_.get_id()) th_.join();
}

bool PsiWorker::push(const uint8_t* d, size_t n) {
  std::lock_guard<std::mutex> l(mx_);
  if (stop_) return false;
  if (queued_ + n > maxBytes_) {  // bounded: never block the streaming thread, never grow
    st_.droppedBytes += n; ++st_.overflowEvents; discontinuity_ = true;
    return false;
  }
  q_.emplace_back(d, d + n);
  queued_ += n; st_.pushedBytes += n;
  if (queued_ > st_.maxQueuedBytes) st_.maxQueuedBytes = queued_;
  cv_.notify_one();
  return true;
}

PsiWorker::Stats PsiWorker::stats() const { std::lock_guard<std::mutex> l(mx_); return st_; }
std::optional<PsiResult> PsiWorker::result() const { std::lock_guard<std::mutex> l(mx_); return res_; }
std::optional<int64_t> PsiWorker::firstVideoPts() const { std::lock_guard<std::mutex> l(mx_); return firstPts_; }
std::vector<int64_t> PsiWorker::videoPtsRecent(uint64_t* base, uint64_t* pesBeforePmt, bool* havePmt) const {
  std::lock_guard<std::mutex> l(mx_);
  if (base) *base = recentBase_;
  if (pesBeforePmt) *pesBeforePmt = pesBeforePmt_;
  if (havePmt) *havePmt = havePmtMark_;
  return recentPts_;
}
PsiStats PsiWorker::parserStats() const { std::lock_guard<std::mutex> l(mx_); return pstats_; }

void PsiWorker::run() {
  for (;;) {
    std::vector<uint8_t> chunk; bool disc = false;
    {
      std::unique_lock<std::mutex> l(mx_);
      cv_.wait(l, [this] { return stop_ || !q_.empty(); });
      if (stop_) return;  // flush on cancellation: pending data is discarded
      chunk = std::move(q_.front()); q_.pop_front(); queued_ -= chunk.size();
      disc = discontinuity_; discontinuity_ = false;
    }
    if (disc) asm_.signalDiscontinuity();  // overflow: reset partial sections, wait for next tables
    std::optional<PsiResult> fresh;
    uint64_t pmtMark = 0; bool markNow = false;
    // Packet by packet, so the exact stream position of PAT/PMT completion relative to the video PES is known.
    for (size_t off = 0; off + 188 <= chunk.size(); off += 188) {
      const bool hadResult = asm_.result().has_value();
      asm_.feed(chunk.data() + off, 188);
      const auto& r = asm_.result();
      if (r && !hadResult && !havePmtMark_) { pmtMark = pts_.count(); markNow = true; }
      if (r) { std::string js = r->toJson(); if (js != lastJson_) { lastJson_ = js; fresh = r; } }
      pts_.feed(chunk.data() + off, 188);   // independent of PAT/PMT: nothing is missed while tables are still arriving
    }
    std::optional<int64_t> firstPts = pts_.firstIdrPts();
    {
      std::lock_guard<std::mutex> l(mx_);
      pstats_ = asm_.stats();
      recentPts_ = pts_.recent(&recentBase_);
      if (markNow) { pesBeforePmt_ = pmtMark; havePmtMark_ = true; }
      if (fresh) res_ = fresh;
      if (firstPts) firstPts_ = firstPts;
    }
    if (fresh && cb_) cb_(generation_, *fresh, firstPts);
  }
}

}  // namespace m14
