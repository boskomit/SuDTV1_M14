#include "config.hpp"
#include <fstream>
#include <set>
#include <nlohmann/json.hpp>
namespace m14 {
bool validToken(const std::string& s) {
  if (s.empty() || s.size() > 64) return false;
  for (unsigned char c : s) if (!(isalnum(c) || c == '_' || c == '.' || c == '-')) return false;
  return s != "." && s != "..";
}
const ServiceCfg* BroadcastConfig::find(const std::string& id) const {
  for (auto& s : services) if (s.id == id) return &s;
  return nullptr;
}
std::optional<BroadcastConfig> BroadcastConfig::load(const std::string& path, std::string* r) {
  auto fail = [&](const char* m) { if (r) *r = m; return std::nullopt; };
  std::ifstream f(path); if (!f) return fail("config missing");
  auto j = nlohmann::json::parse(f, nullptr, false);
  if (j.is_discarded() || j.value("schemaVersion", 0) != 1 || !j.contains("services")) return fail("bad config");
  try {
    BroadcastConfig c;
    c.instance = j.at("broadcastInstanceId").get<std::string>();
    c.epochUtcMs = j.at("epochUtcMs").get<int64_t>();
    c.mediaDir = j.at("mediaDir").get<std::string>();
    if (!validToken(c.instance) || c.epochUtcMs <= 0) return fail("bad instance/epoch");
    c.videoPid = j.at("mpegts").value("videoPid", 256); c.audioPid = j.at("mpegts").value("audioPid", 257);
    std::set<std::string> ids; std::set<int> nums;
    for (auto& s : j["services"]) {
      ServiceCfg sc{s.at("id").get<std::string>(), s.at("name").get<std::string>(), s.at("number").get<int>(), {}};
      if (!validToken(sc.id) || !ids.insert(sc.id).second || !nums.insert(sc.number).second || sc.number < 1) return fail("bad service id/number");
      for (auto& p : s.at("programmes")) {
        ProgrammeCfg pc{p.at("assetId").get<std::string>(), p.at("title").get<std::string>(), p.at("durationUs").get<int64_t>(), {}, {}};
        auto ref = [&](const char* q) { auto& a = p.at("assets").at(q); return AssetRef{a.at("path").get<std::string>(), a.at("sha256").get<std::string>(), a.at("index").get<std::string>()}; };
        pc.high = ref("high"); pc.low = ref("low");
        if (!validToken(pc.assetId) || pc.durationUs <= 0 || !validToken(pc.high.path) || !validToken(pc.low.path) || !validToken(pc.high.index) || !validToken(pc.low.index)) return fail("bad programme");
        sc.programmes.push_back(pc);
      }
      if (sc.programmes.empty()) return fail("service without programmes");
      c.services.push_back(std::move(sc));
    }
    if (c.services.empty()) return fail("no services");
    return c;
  } catch (...) { return fail("config schema violation"); }
}
}  // namespace m14
