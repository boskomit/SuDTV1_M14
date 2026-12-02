#include "asset_index.hpp"
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include "sha256.hpp"
namespace m14 {
static void why(std::string* r, const char* m) { if (r) *r = m; }
std::optional<AssetIndex> AssetIndex::fromEntries(std::vector<IndexEntry> e, int64_t dur, std::string* r) {
  if (e.empty()) { why(r, "empty index"); return std::nullopt; }
  if (dur <= 0) { why(r, "bad duration"); return std::nullopt; }
  if (e.front().timeUs != 0) { why(r, "first entry not at 0"); return std::nullopt; }
  for (size_t i = 1; i < e.size(); ++i)
    if (e[i].timeUs <= e[i - 1].timeUs) { why(r, "unsorted entries"); return std::nullopt; }
  if (e.back().timeUs >= dur) { why(r, "entry beyond duration"); return std::nullopt; }
  AssetIndex a; a.entries_ = std::move(e); a.durationUs_ = dur; return a;
}
std::optional<AssetIndex> AssetIndex::load(const std::string& path, const std::string& asset, std::string* r) {
  std::ifstream f(path); if (!f) { why(r, "index missing"); return std::nullopt; }
  nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
  if (j.is_discarded() || !j.contains("entries") || !j.contains("assetHash") || !j.contains("durationUs")) { why(r, "malformed index"); return std::nullopt; }
  if (!asset.empty() && sha256File(asset) != j["assetHash"].get<std::string>()) { why(r, "asset hash mismatch"); return std::nullopt; }
  std::vector<IndexEntry> e;
  for (auto& x : j["entries"]) e.push_back({x.at("timeUs").get<int64_t>(), x.at("pos").get<int64_t>()});
  return fromEntries(std::move(e), j["durationUs"].get<int64_t>(), r);
}
std::optional<IndexEntry> AssetIndex::lookup(int64_t t) const {
  if (t < entries_.front().timeUs || t >= durationUs_) return std::nullopt;
  auto it = std::upper_bound(entries_.begin(), entries_.end(), t, [](int64_t v, const IndexEntry& x) { return v < x.timeUs; });
  return *(it - 1);
}
}  // namespace m14
