#include "sqlite_cache.hpp"

#include <sqlite3.h>

namespace m14 {
SqliteCache::SqliteCache(const std::string& path) {
  if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) { sqlite3_close(db_); db_ = nullptr; return; }
  exec("PRAGMA synchronous=FULL");
  exec("CREATE TABLE IF NOT EXISTS catalogue(id INTEGER PRIMARY KEY CHECK(id=1), json TEXT NOT NULL, retrieved_utc_ms INTEGER NOT NULL)");
  exec("CREATE TABLE IF NOT EXISTS epg(service_id TEXT PRIMARY KEY, json TEXT NOT NULL, retrieved_utc_ms INTEGER NOT NULL)");
}
SqliteCache::~SqliteCache() { if (db_) sqlite3_close(db_); }
bool SqliteCache::exec(const char* sql) { return db_ && sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) == SQLITE_OK; }

static std::optional<CachedBlob> loadRow(sqlite3* db, const char* sql, const std::string* key) {
  sqlite3_stmt* st = nullptr;
  if (!db || sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) return std::nullopt;
  if (key) sqlite3_bind_text(st, 1, key->c_str(), -1, SQLITE_TRANSIENT);
  std::optional<CachedBlob> r;
  if (sqlite3_step(st) == SQLITE_ROW)
    r = CachedBlob{reinterpret_cast<const char*>(sqlite3_column_text(st, 0)), sqlite3_column_int64(st, 1)};
  sqlite3_finalize(st);
  return r;
}
std::optional<CachedBlob> SqliteCache::loadCatalogue() { return loadRow(db_, "SELECT json, retrieved_utc_ms FROM catalogue WHERE id=1", nullptr); }
std::optional<CachedBlob> SqliteCache::loadEpg(const std::string& id) { return loadRow(db_, "SELECT json, retrieved_utc_ms FROM epg WHERE service_id=?1", &id); }

static bool upsert(sqlite3* db, const char* sql, const std::string* key, const CachedBlob& b) {
  if (!db) return false;
  if (sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) != SQLITE_OK) return false;
  sqlite3_stmt* st = nullptr; bool ok = false;
  if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) == SQLITE_OK) {
    int i = 1;
    if (key) sqlite3_bind_text(st, i++, key->c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, i++, b.json.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, i, b.retrievedUtcMs);
    ok = sqlite3_step(st) == SQLITE_DONE;
  }
  if (st) sqlite3_finalize(st);
  sqlite3_exec(db, ok ? "COMMIT" : "ROLLBACK", nullptr, nullptr, nullptr);
  return ok;
}
bool SqliteCache::storeCatalogue(const CachedBlob& b) { return upsert(db_, "INSERT OR REPLACE INTO catalogue(id,json,retrieved_utc_ms) VALUES(1,?1,?2)", nullptr, b); }
bool SqliteCache::storeEpg(const std::string& id, const CachedBlob& b) { return upsert(db_, "INSERT OR REPLACE INTO epg(service_id,json,retrieved_utc_ms) VALUES(?1,?2,?3)", &id, b); }

bool SqliteCache::dropEpgExcept(const std::vector<std::string>& keep) {
  if (!db_) return false;
  sqlite3_exec(db_, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr);
  bool ok = true;
  sqlite3_stmt* sel = nullptr; std::vector<std::string> drop;
  if (sqlite3_prepare_v2(db_, "SELECT service_id FROM epg", -1, &sel, nullptr) == SQLITE_OK) {
    while (sqlite3_step(sel) == SQLITE_ROW) {
      std::string id = reinterpret_cast<const char*>(sqlite3_column_text(sel, 0)); bool k = false;
      for (auto& x : keep) k |= x == id;
      if (!k) drop.push_back(id);
    }
    sqlite3_finalize(sel);
  }
  for (auto& id : drop) {
    sqlite3_stmt* d = nullptr;
    if (sqlite3_prepare_v2(db_, "DELETE FROM epg WHERE service_id=?1", -1, &d, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(d, 1, id.c_str(), -1, SQLITE_TRANSIENT); ok &= sqlite3_step(d) == SQLITE_DONE; sqlite3_finalize(d);
    }
  }
  sqlite3_exec(db_, ok ? "COMMIT" : "ROLLBACK", nullptr, nullptr, nullptr);
  return ok;
}
}  // namespace m14
