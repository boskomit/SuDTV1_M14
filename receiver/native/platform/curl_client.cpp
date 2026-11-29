#include "curl_client.hpp"
#include "http_get.hpp"

namespace m14 {
CurlMetadataClient::CurlMetadataClient(std::string base, const IClock& c, Deliver d) : base_(std::move(base)), clock_(c), deliver_(std::move(d)) {
  th_ = std::thread([this] { run(); });
}
CurlMetadataClient::~CurlMetadataClient() {
  { std::lock_guard<std::mutex> l(mx_); stop_ = true; abortActive_ = true; }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
}
void CurlMetadataClient::fetch(const MetaRequest& r) { { std::lock_guard<std::mutex> l(mx_); q_.push_back(r); } cv_.notify_one(); }
void CurlMetadataClient::cancel(uint64_t t) {
  std::lock_guard<std::mutex> l(mx_);
  cancelled_.insert(t);
  if (active_ == t) abortActive_ = true;
}
void CurlMetadataClient::run() {
  for (;;) {
    MetaRequest r;
    {
      std::unique_lock<std::mutex> l(mx_);
      cv_.wait(l, [this] { return stop_ || !q_.empty(); });
      if (stop_) return;
      r = q_.front(); q_.pop_front();
      if (cancelled_.erase(r.token)) continue;
      active_ = r.token; abortActive_ = false;
    }
    std::string url = base_;
    switch (r.kind) {
      case MetaKind::Catalogue: url += "/v1/services"; break;
      case MetaKind::Epg: url += "/v1/services/" + r.serviceId + "/epg"; break;
      case MetaKind::Clock: url += "/v1/clock"; break;
    }
    MetaResponse resp; resp.token = r.token; resp.kind = r.kind; resp.serviceId = r.serviceId;
    resp.sentMonoUs = clock_.nowUs();
    HttpResult h = httpGet(url, r.deadlineMs, &abortActive_);
    resp.receivedMonoUs = clock_.nowUs();
    resp.httpStatus = h.status; resp.body = std::move(h.body); resp.error = std::move(h.error);
    bool wasCancelled;
    { std::lock_guard<std::mutex> l(mx_); wasCancelled = cancelled_.erase(r.token) > 0; active_ = 0; }
    if (!wasCancelled && deliver_) deliver_(resp);  // obsolete requests are dropped
  }
}
}  // namespace m14
