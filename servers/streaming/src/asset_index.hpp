// Random-access index of one prepared asset (TR-18). Seeks only to verified
// IDR points; invalid/mismatched indexes are rejected, never guessed.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
namespace m14 {
struct IndexEntry { int64_t timeUs; int64_t pos; };
class AssetIndex {
 public:
  // Loads index JSON; if assetPath is non-empty the asset's sha256 must equal
  // the recorded hash. Returns nullopt (with reason) on any inconsistency.
  static std::optional<AssetIndex> load(const std::string& indexJsonPath,
                                        const std::string& assetPath,
                                        std::string* reason = nullptr);
  static std::optional<AssetIndex> fromEntries(std::vector<IndexEntry> e, int64_t durationUs,
                                               std::string* reason = nullptr);
  // Greatest random-access time <= localUs; nullopt if localUs < first entry or out of range.
  std::optional<IndexEntry> lookup(int64_t localUs) const;
  int64_t durationUs() const { return durationUs_; }
  const std::vector<IndexEntry>& entries() const { return entries_; }
 private:
  std::vector<IndexEntry> entries_;
  int64_t durationUs_ = 0;
};
}  // namespace m14
