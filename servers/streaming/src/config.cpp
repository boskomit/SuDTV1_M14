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
  BroadcastConfig c; std::set<std::string> ids; std::set<int> nums;
  if (j.contains("mpegts")) { c.videoPid = j["mpegts"].value("videoPid", 256); c.audioPid = j["mpegts"].value("audioPid", 257); }
  for (auto& s : j["services"]) {
    ServiceCfg sc{s.at("id").get<std::string>(), s.at("name").get<std::string>(), s.at("number").get<int>(), {}};
    if (!validToken(sc.id) || !ids.insert(sc.id).second || !nums.insert(sc.number).second || sc.number < 1) return fail("bad service id/number");
    for (auto& p : s.at("programmes")) {
      ProgrammeCfg pc{p.at("assetId").get<std::string>(), p.at("title").get<std::string>(), int64_t(p.at("durationSec").get<double>() * 1e6)};
      if (!validToken(pc.assetId) || pc.durationUs <= 0) return fail("bad programme");
      sc.programmes.push_back(pc);
    }
    if (sc.programmes.empty()) return fail("service without programmes");
    c.services.push_back(std::move(sc));
  }
  if (c.services.empty()) return fail("no services");
  return c;
}
}  // namespace m14
