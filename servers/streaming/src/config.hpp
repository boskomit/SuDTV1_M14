// Shared immutable broadcast configuration (TR-12).
#pragma once
#include <string>
#include <vector>
#include <optional>
#include "m14/timeline.hpp"
namespace m14 {
struct ProgrammeCfg { std::string assetId, title; int64_t durationUs; };
struct ServiceCfg { std::string id, name; int number; std::vector<ProgrammeCfg> programmes; };
struct BroadcastConfig {
  std::vector<ServiceCfg> services;
  int videoPid = 256, audioPid = 257;
  static std::optional<BroadcastConfig> load(const std::string& path, std::string* reason);
  const ServiceCfg* find(const std::string& id) const;
};
bool validToken(const std::string& s);  // path-safe id: [A-Za-z0-9_.-]{1,64}
}  // namespace m14
