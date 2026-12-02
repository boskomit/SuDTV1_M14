// Portable ports (TR-03): the core only sees these interfaces and standard value types.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "m14/controller.hpp"
#include "m14/metadata.hpp"
#include "m14/psi.hpp"

namespace m14 {

// ---- IMetadataClient: asynchronous, token + deadline, completions return through the control queue ----
enum class MetaKind { Catalogue, Epg, Clock };
struct MetaRequest { uint64_t token = 0; MetaKind kind = MetaKind::Catalogue; std::string serviceId; int deadlineMs = 5000; };
struct MetaResponse {
  uint64_t token = 0;
  MetaKind kind = MetaKind::Catalogue;
  std::string serviceId;
  int httpStatus = 0;        // 0: transport failure/timeout
  std::string body, error;
  int64_t sentMonoUs = 0, receivedMonoUs = 0;
};
struct IMetadataClient {
  // The platform delivers the response to Receiver::onMetadataResponse on the control executor.
  virtual void fetch(const MetaRequest&) = 0;
  virtual void cancel(uint64_t token) = 0;
  virtual ~IMetadataClient() = default;
};

// ---- ICache: atomic replacement of last valid snapshots (raw validated JSON + UTC retrieval time) ----
struct CachedBlob { std::string json; int64_t retrievedUtcMs = 0; };
struct ICache {
  virtual std::optional<CachedBlob> loadCatalogue() = 0;
  virtual bool storeCatalogue(const CachedBlob&) = 0;          // one transaction
  virtual std::optional<CachedBlob> loadEpg(const std::string& serviceId) = 0;
  virtual bool storeEpg(const std::string& serviceId, const CachedBlob&) = 0;
  virtual bool dropEpgExcept(const std::vector<std::string>& keepServiceIds) = 0;
  virtual ~ICache() = default;
};

// ---- IClock (extends the controller's monotonic clock with UTC) ----
struct IWallClock : IClock {
  virtual int64_t utcMs() const = 0;
};

// ---- IEventSink: immutable snapshots out of the core ----
struct MetadataStatus {
  bool catalogueStale = false, catalogueAvailable = false;
  std::string error;  // last metadata failure reason, empty if none
};
struct IEventSink {
  virtual void onPlayback(const Snapshot&, float volume, bool muted) = 0;
  virtual void onCatalogue(const CatalogueData&, const MetadataStatus&) = 0;
  virtual void onEpg(const EpgData&, bool stale) = 0;
  virtual void onMetadataStatus(const MetadataStatus&) = 0;
  virtual void onPsi(uint64_t generation, const std::string& requestId, const std::string& json) = 0;
  virtual void onTrace(const std::string& line) = 0;  // TR-34 evidence lines
  virtual ~IEventSink() = default;
};

}  // namespace m14
