// IMetadataClient over libcurl: a worker thread executes requests with the 5 s deadline; completions are
// handed to a callback which the platform marshals onto the control executor (never the UI thread).
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <thread>
#include "m14/ports.hpp"

namespace m14 {
class CurlMetadataClient : public IMetadataClient {
 public:
  using Deliver = std::function<void(const MetaResponse&)>;
  CurlMetadataClient(std::string metadataBase, const IClock& clock, Deliver deliver);
  ~CurlMetadataClient() override;
  void fetch(const MetaRequest& r) override;
  void cancel(uint64_t token) override;
 private:
  void run();
  std::string base_;
  const IClock& clock_;
  Deliver deliver_;
  std::mutex mx_;
  std::condition_variable cv_;
  std::deque<MetaRequest> q_;
  std::set<uint64_t> cancelled_;
  uint64_t active_ = 0;
  std::atomic<bool> abortActive_{false};
  bool stop_ = false;
  std::thread th_;
};
}  // namespace m14
