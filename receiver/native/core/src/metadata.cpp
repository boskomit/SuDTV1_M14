#include "m14/metadata.hpp"

#include <algorithm>
#include <set>

#include <nlohmann/json.hpp>

namespace m14 {
using nlohmann::json;

static std::nullopt_t fail(std::string* r, const char* m) { if (r) *r = m; return std::nullopt; }

std::optional<CatalogueData> parseCatalogue(const std::string& text, std::string* r) {
  try {
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return fail(r, "not json");
    if (j.at("schemaVersion").get<int>() != 1) return fail(r, "schemaVersion");
    if (!j.at("complete").get<bool>()) return fail(r, "incomplete catalogue");
    CatalogueData c;
    c.revision = j.at("revision").get<std::string>();
    c.instance = j.at("broadcastInstanceId").get<std::string>();
    c.epochUtcMs = j.at("epochUtcMs").get<int64_t>();
    j.at("serverUtcMs").get<int64_t>();
    std::set<std::string> ids; std::set<int> nums;
    for (auto& s : j.at("services")) {
      ServiceInfo si;
      si.id = s.at("id").get<std::string>();
      si.number = s.at("number").get<int>();
      si.name = s.at("name").get<std::string>();
      if (si.id.empty() || si.number < 1 || !ids.insert(si.id).second || !nums.insert(si.number).second)
        return fail(r, "duplicate or invalid service id/number");
      auto& va = s.at("variants");
      if (!va.is_array() || va.size() != 2) return fail(r, "exactly two variants required");
      std::set<std::string> vids;
      for (auto& v : va) {
        VariantInfo vi{v.at("id").get<std::string>(), v.at("label").get<std::string>(), v.at("rtspUri").get<std::string>()};
        if ((vi.id != "high" && vi.id != "low") || vi.rtspUri.empty()) return fail(r, "variant must be high/low with rtspUri");
        vids.insert(vi.id);
        si.variants.push_back(std::move(vi));
      }
      if (vids.size() != 2) return fail(r, "variants must be high and low");
      c.services.push_back(std::move(si));
    }
    std::sort(c.services.begin(), c.services.end(), [](auto& a, auto& b) { return a.number < b.number; });
    return c;
  } catch (...) { return fail(r, "schema violation"); }
}

std::optional<EpgData> parseEpg(const std::string& serviceId, const std::string& text, std::string* r) {
  try {
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return fail(r, "not json");
    EpgData e; e.serviceId = serviceId;
    e.instance = j.at("instance").get<std::string>();
    e.coverageStartUtcMs = j.at("coverageStartUtcMs").get<int64_t>();
    e.coverageEndUtcMs = j.at("coverageEndUtcMs").get<int64_t>();
    e.generatedAtUtcMs = j.at("generatedAtUtcMs").get<int64_t>();
    if (e.coverageEndUtcMs <= e.coverageStartUtcMs) return fail(r, "bad coverage");
    std::set<std::string> ids; int64_t prevStart = INT64_MIN;
    for (auto& p : j.at("programmes")) {
      ProgrammeInfo pi{p.at("occurrenceId").get<std::string>(), p.at("title").get<std::string>(),
                       p.at("startUtcMs").get<int64_t>(), p.at("endUtcMs").get<int64_t>()};
      if (pi.endUtcMs <= pi.startUtcMs) return fail(r, "bad programme interval");
      if (pi.startUtcMs < prevStart) return fail(r, "programmes not ordered");
      if (!ids.insert(pi.occurrenceId).second) return fail(r, "duplicate occurrence id");
      prevStart = pi.startUtcMs;
      e.programmes.push_back(std::move(pi));
    }
    return e;
  } catch (...) { return fail(r, "schema violation"); }
}

std::optional<ClockSample> parseClock(const std::string& text, std::string* r) {
  try {
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return fail(r, "not json");
    ClockSample c;
    c.instance = j.at("instance").get<std::string>();
    c.epochUtcMs = j.at("epochUtcMs").get<int64_t>();
    c.livePositionUs = j.at("livePositionUs").get<int64_t>();
    c.serverUtcMs = j.at("serverUtcMs").get<int64_t>();
    if (c.livePositionUs < 0) return fail(r, "negative live position");
    return c;
  } catch (...) { return fail(r, "schema violation"); }
}

}  // namespace m14
