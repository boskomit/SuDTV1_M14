// Minimal blocking HTTP/1.1 GET with a total deadline (platform adapter for the
// metadata/anchor ports). Plain http only; this is a controlled-network demo.
#pragma once
#include <string>
namespace m14 {
struct HttpResult { int status = 0; std::string body; std::string error; };
HttpResult httpGet(const std::string& url, int timeoutMs);
}
