// ICache over SQLite (TR-15): last valid snapshots, atomic transactions that include the UTC retrieval time.
#pragma once
#include <string>
#include "m14/ports.hpp"
struct sqlite3;
namespace m14 {
class SqliteCache : public ICache {
 public:
  explicit SqliteCache(const std::string& path);  // ":memory:" allowed
  ~SqliteCache() override;
  bool ok() const { return db_ != nullptr; }
  std::optional<CachedBlob> loadCatalogue() override;
  bool storeCatalogue(const CachedBlob&) override;
  std::optional<CachedBlob> loadEpg(const std::string& serviceId) override;
  bool storeEpg(const std::string& serviceId, const CachedBlob&) override;
  bool dropEpgExcept(const std::vector<std::string>& keep) override;
 private:
  bool exec(const char* sql);
  sqlite3* db_ = nullptr;
};
}  // namespace m14
