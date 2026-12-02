// ServiceRepository (TR-15, FR-01.*, FR-03.04, FR-08.05, NFR-26): catalogue/EPG cache policy.
// Single-threaded: driven from the control executor (completions are marshalled by the platform).
#pragma once
#include <map>
#include <set>
#include "m14/ports.hpp"

namespace m14 {

class ServiceRepository {
 public:
  static constexpr int64_t kCatalogueRefreshUs = 24LL * 3600 * 1000000;
  static constexpr int64_t kEpgRefreshUs = 6LL * 3600 * 1000000;
  static constexpr int kDeadlineMs = 5000;  // NFR-08

  ServiceRepository(IWallClock& clock, IMetadataClient& net, ICache& cache, IEventSink& sink);

  // Startup: load last valid snapshots (stale if older than policy), then trigger catalogue retrieval.
  void start();
  void setSelectedService(const std::string& serviceId);  // triggers EPG retrieval when missing/stale
  void requestGuide();
  void retry();                                             // manual retry after failure (FR-08.05)
  void tick();                                              // 24 h / 6 h timers (monotonic)
  void onResponse(const MetaResponse& r);                   // completion from the platform

  const std::optional<CatalogueData>& catalogue() const { return catalogue_; }
  std::optional<EpgData> epg(const std::string& serviceId) const;
  bool catalogueStale() const;
  bool epgStale(const std::string& serviceId) const;
  MetadataStatus status() const;

 private:
  struct Meta { int64_t okMonoUs = 0; int64_t okUtcMs = 0; bool loadedFromCache = false; };
  void fetchCatalogue();
  void fetchEpg(const std::string& serviceId);
  void ensureEpg(const std::string& serviceId);
  bool isStale(const Meta& m, int64_t maxAgeUs) const;
  void publishStatus();

  IWallClock& clock_;
  IMetadataClient& net_;
  ICache& cache_;
  IEventSink& sink_;
  std::optional<CatalogueData> catalogue_;
  Meta catMeta_;
  bool catMetaValid_ = false;
  std::map<std::string, EpgData> epgs_;
  std::map<std::string, Meta> epgMeta_;
  std::string selected_;
  std::string lastError_;
  uint64_t nextToken_ = 1;
  uint64_t catToken_ = 0;
  std::map<std::string, uint64_t> epgTokens_;
  int64_t lastCatAttemptMono_ = 0;
  int64_t lastEpgAttemptMono_ = 0;
};

}  // namespace m14
