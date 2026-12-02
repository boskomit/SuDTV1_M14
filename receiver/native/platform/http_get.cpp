#include "http_get.hpp"

#include <curl/curl.h>

#include <mutex>

namespace m14 {
namespace {
std::once_flag gInit;
size_t onData(char* p, size_t sz, size_t n, void* u) { static_cast<std::string*>(u)->append(p, sz * n); return sz * n; }
}  // namespace

HttpResult httpGet(const std::string& url, int timeoutMs, const std::atomic<bool>* cancel) {
  std::call_once(gInit, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
  HttpResult r;
  CURL* c = curl_easy_init();
  CURLM* m = curl_multi_init();
  if (!c || !m) { r.error = "curl init"; if (c) curl_easy_cleanup(c); if (m) curl_multi_cleanup(m); return r; }
  curl_easy_setopt(c, CURLOPT_URL, url.c_str());
  curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http");
  curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, long(timeoutMs));        // total deadline (connect + transfer)
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, long(timeoutMs));
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onData);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &r.body);
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(c, CURLOPT_MAXFILESIZE, 8L * 1024 * 1024);
  curl_multi_add_handle(m, c);
  // Drive the transfer in 20 ms slices so a cancel request is honoured promptly even while idle.
  int running = 1; bool cancelled = false;
  while (running) {
    if (cancel && cancel->load()) { cancelled = true; break; }
    curl_multi_perform(m, &running);
    if (running) { int nfds = 0; curl_multi_poll(m, nullptr, 0, 20, &nfds); }
  }
  CURLcode rc = CURLE_OK;
  if (cancelled) rc = CURLE_ABORTED_BY_CALLBACK;
  else { int left = 0; while (CURLMsg* msg = curl_multi_info_read(m, &left)) if (msg->msg == CURLMSG_DONE) rc = msg->data.result; }
  if (rc == CURLE_OK) { long st = 0; curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &st); r.status = int(st); }
  else r.error = rc == CURLE_OPERATION_TIMEDOUT ? "timeout" : rc == CURLE_ABORTED_BY_CALLBACK ? "cancelled" : curl_easy_strerror(rc);
  curl_multi_remove_handle(m, c);
  curl_easy_cleanup(c);
  curl_multi_cleanup(m);
  return r;
}
}  // namespace m14
