#include "http_get.hpp"
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <chrono>
#include <cstring>
namespace m14 {
HttpResult httpGet(const std::string& url, int timeoutMs) {
  HttpResult r;
  auto t0 = std::chrono::steady_clock::now();
  auto left = [&] { return timeoutMs - int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()); };
  if (url.rfind("http://", 0) != 0) { r.error = "unsupported scheme"; return r; }
  std::string rest = url.substr(7), hostport = rest.substr(0, rest.find('/')), path = rest.find('/') == std::string::npos ? "/" : rest.substr(rest.find('/'));
  std::string host = hostport, port = "80";
  if (auto c = hostport.find(':'); c != std::string::npos) { host = hostport.substr(0, c); port = hostport.substr(c + 1); }
  addrinfo hints{}, *res = nullptr; hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || !res) { r.error = "resolve"; return r; }
  int s = socket(res->ai_family, res->ai_socktype, 0);
  fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
  int cr = connect(s, res->ai_addr, res->ai_addrlen); freeaddrinfo(res);
  auto wait = [&](short ev) { pollfd p{s, ev, 0}; int w = left(); if (w <= 0) return false; return poll(&p, 1, w) > 0 && (p.revents & ev); };
  if (cr < 0 && !(errno == EINPROGRESS && wait(POLLOUT))) { close(s); r.error = "connect"; return r; }
  std::string req = "GET " + path + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\nAccept: application/json\r\n\r\n";
  size_t off = 0;
  while (off < req.size()) { if (!wait(POLLOUT)) { close(s); r.error = "timeout"; return r; } ssize_t n = send(s, req.data() + off, req.size() - off, MSG_NOSIGNAL); if (n > 0) off += n; else if (errno != EAGAIN) { close(s); r.error = "send"; return r; } }
  std::string raw; char buf[4096];
  for (;;) {
    if (!wait(POLLIN)) { close(s); r.error = "timeout"; return r; }
    ssize_t n = recv(s, buf, sizeof buf, 0);
    if (n > 0) raw.append(buf, n); else if (n == 0) break; else if (errno != EAGAIN) { close(s); r.error = "recv"; return r; }
  }
  close(s);
  auto he = raw.find("\r\n\r\n");
  if (raw.rfind("HTTP/1.", 0) != 0 || he == std::string::npos) { r.error = "bad response"; return r; }
  r.status = atoi(raw.c_str() + 9);
  std::string head = raw.substr(0, he), body = raw.substr(he + 4);
  if (head.find("chunked") != std::string::npos) {  // decode chunked transfer
    std::string out; size_t p = 0;
    while (p < body.size()) { size_t e = body.find("\r\n", p); if (e == std::string::npos) break; size_t len = strtoul(body.substr(p, e - p).c_str(), nullptr, 16); if (!len) break; out.append(body, e + 2, len); p = e + 2 + len + 2; }
    body = out;
  }
  r.body = body;
  return r;
}
}  // namespace m14
