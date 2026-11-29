// libcurl-based blocking HTTP GET with a total deadline and cancellation (TR-15). Plain http only.
#pragma once
#include <atomic>
#include <string>
namespace m14 {
struct HttpResult { int status = 0; std::string body; std::string error; };
// Total time (connect + transfer) never exceeds timeoutMs; *cancel (if given) aborts the transfer promptly.
HttpResult httpGet(const std::string& url, int timeoutMs, const std::atomic<bool>* cancel = nullptr);
}  // namespace m14
