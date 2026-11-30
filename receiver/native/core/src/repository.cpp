#include "m14/repository.hpp"
#include <algorithm>

namespace m14 {

ServiceRepository::ServiceRepository(IWallClock& c, IMetadataClient& n, ICache& ca, IEventSink& s)
    : clock_(c), net_(n), cache_(ca), sink_(s) {}

// Age policy: monotonic age within this process; for data loaded from the cache the persisted UTC retrieval
// time is used, and a future or otherwise anomalous timestamp is treated as stale (design section 4).
bool ServiceRepository::isStale(const Meta& m, int64_t maxAgeUs) const {
  if (m.loadedFromCache) {
    const int64_t ageMs = clock_.utcMs() - m.okUtcMs;
    if (ageMs < 0) return true;
    return ageMs * 1000 > maxAgeUs;
  }
  return clock_.nowUs() - m.okMonoUs > maxAgeUs;
}

bool ServiceRepository::catalogueStale() const { return !catalogue_ || !catMetaValid_ || isStale(catMeta_, kCatalogueRefreshUs); }
bool ServiceRepository::epgStale(const std::string& id) const {
  auto it = epgMeta_.find(id);
  return it == epgMeta_.end() || isStale(it->second, kEpgRefreshUs);
}
std::optional<EpgData> ServiceRepository::epg(const std::string& id) const {
  auto it = epgs_.find(id);
  if (it == epgs_.end()) return std::nullopt;
  return it->second;
}
MetadataStatus ServiceRepository::status() const {
  MetadataStatus st;
  st.catalogueAvailable = catalogue_.has_value();
  st.catalogueStale = catalogue_.has_value() && (catalogueStale() || !lastError_.empty());
  st.error = lastError_;
  return st;
}
void ServiceRepository::publishStatus() { sink_.onMetadataStatus(status()); }

void ServiceRepository::start() {
  if (auto blob = cache_.loadCatalogue()) {
    std::string why;
    if (auto c = parseCatalogue(blob->json, &why)) {
      catalogue_ = *c;
      catMeta_ = {0, blob->retrievedUtcMs, true};
      catMetaValid_ = true;
      sink_.onCatalogue(*catalogue_, status());
    } else sink_.onTrace("cache: ignoring invalid cached catalogue: " + why);
  }
  fetchCatalogue();  // boot refresh regardless of cache age (FR-01.05)
}

void ServiceRepository::fetchCatalogue() {
  if (catToken_) net_.cancel(catToken_);  // obsolete requests are cancelled
  catToken_ = nextToken_++;
  lastCatAttemptMono_ = clock_.nowUs();
  net_.fetch({catToken_, MetaKind::Catalogue, "", kDeadlineMs});
}

void ServiceRepository::fetchEpg(const std::string& id) {
  if (auto it = epgTokens_.find(id); it != epgTokens_.end()) net_.cancel(it->second);
  const uint64_t t = nextToken_++;
  epgTokens_[id] = t;
  if (id == selected_) lastEpgAttemptMono_ = clock_.nowUs();
  net_.fetch({t, MetaKind::Epg, id, kDeadlineMs});
}

void ServiceRepository::setSelectedService(const std::string& id) {
  selected_ = id;
  if (id.empty()) return;
  if (epgTokens_.count(id)) lastEpgAttemptMono_ = clock_.nowUs();
  ensureEpg(id);
}

void ServiceRepository::requestGuide() {
  if (!catalogue_) return;
  for (const auto& service : catalogue_->services) ensureEpg(service.id);
}

void ServiceRepository::ensureEpg(const std::string& id) {
  if (epgs_.find(id) == epgs_.end()) {  // try the persisted copy first
    if (auto blob = cache_.loadEpg(id)) {
      if (auto e = parseEpg(id, blob->json); e && (!catalogue_ || e->instance == catalogue_->instance)) {
        epgs_[id] = *e;
        epgMeta_[id] = {0, blob->retrievedUtcMs, true};
        sink_.onEpg(*e, epgStale(id));
      }
    }
  }
  if (!epgTokens_.count(id) && epgStale(id)) fetchEpg(id);
}

void ServiceRepository::retry() { fetchCatalogue(); if (!selected_.empty()) fetchEpg(selected_); }

void ServiceRepository::tick() {
  const int64_t now = clock_.nowUs();
  // Failed retrieval never resets age; the periodic timer simply tries again at the policy interval.
  if (now - lastCatAttemptMono_ >= kCatalogueRefreshUs) fetchCatalogue();
  if (!selected_.empty() && now - lastEpgAttemptMono_ >= kEpgRefreshUs) fetchEpg(selected_);
}

void ServiceRepository::onResponse(const MetaResponse& r) {
  if (r.kind == MetaKind::Clock) return;
  const bool isCat = r.kind == MetaKind::Catalogue;
  // Ignore completions of cancelled/obsolete requests.
  if (isCat ? r.token != catToken_ : (epgTokens_.find(r.serviceId) == epgTokens_.end() || epgTokens_[r.serviceId] != r.token)) return;
  if (isCat) catToken_ = 0; else epgTokens_.erase(r.serviceId);

  if (r.httpStatus != 200) {
    lastError_ = (isCat ? "catalogue: " : "epg: ") + (r.httpStatus ? "HTTP " + std::to_string(r.httpStatus) : r.error);
    sink_.onTrace("metadata failure: " + lastError_);
    publishStatus();
    return;
  }
  std::string why;
  if (isCat) {
    auto c = parseCatalogue(r.body, &why);
    if (!c) { lastError_ = "catalogue invalid: " + why; sink_.onTrace(lastError_); publishStatus(); return; }
    const bool newInstance = catalogue_ && catalogue_->instance != c->instance;
    if (newInstance) {
      for (const auto& entry : epgTokens_) net_.cancel(entry.second);
      epgTokens_.clear();
      epgs_.clear();
      epgMeta_.clear();
    }
    // Only a valid complete response may add/update/remove services (FR-01.04).
    if (!cache_.storeCatalogue({r.body, clock_.utcMs()})) sink_.onTrace("cache: catalogue store failed");
    std::vector<std::string> keep; for (auto& s : c->services) keep.push_back(s.id);
    cache_.dropEpgExcept(keep);
    for (auto it = epgs_.begin(); it != epgs_.end();) { if (std::find(keep.begin(), keep.end(), it->first) == keep.end()) { epgMeta_.erase(it->first); it = epgs_.erase(it); } else ++it; }
    catalogue_ = *c;
    catMeta_ = {clock_.nowUs(), clock_.utcMs(), false};
    catMetaValid_ = true;
    lastError_.clear();
    sink_.onCatalogue(*catalogue_, status());
    if (!selected_.empty() && std::find(keep.begin(), keep.end(), selected_) == keep.end()) selected_.clear();
    if (newInstance && !selected_.empty()) ensureEpg(selected_);
  } else {
    auto e = parseEpg(r.serviceId, r.body, &why);
    if (!e) { lastError_ = "epg invalid: " + why; sink_.onTrace(lastError_); publishStatus(); return; }
    if (catalogue_ && !catalogue_->instance.empty() && e->instance != catalogue_->instance) {
      lastError_ = "epg: stale broadcast instance"; sink_.onTrace(lastError_); publishStatus(); return;
    }
    cache_.storeEpg(r.serviceId, {r.body, clock_.utcMs()});
    epgs_[r.serviceId] = *e;
    epgMeta_[r.serviceId] = {clock_.nowUs(), clock_.utcMs(), false};
    lastError_.clear();
    sink_.onEpg(*e, false);
  }
  publishStatus();
}

}  // namespace m14
