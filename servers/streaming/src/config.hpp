// Shared immutable run configuration written by the launcher (TR-12): one instance id and epoch for both processes.
#pragma once
#include <optional>
#include <string>
#include <vector>
#include "m14/timeline.hpp"
namespace m14 {
struct AssetRef { std::string path, sha256, index; };
struct ProgrammeCfg { std::string assetId, title; int64_t durationUs; AssetRef high, low; };
struct ServiceCfg { std::string id, name; int number; std::vector<ProgrammeCfg> programmes; };
struct BroadcastConfig {
  std::string instance, mediaDir;
  int64_t epochUtcMs = 0;
  std::vector<ServiceCfg> services;
  int videoPid = 256, audioPid = 257;
  static std::optional<BroadcastConfig> load(const std::string& path, std::string* reason);
  const ServiceCfg* find(const std::string& id) const;
};
bool validToken(const std::string& s);  // path-safe id: [A-Za-z0-9_.-]{1,64}
}  // namespace m14
