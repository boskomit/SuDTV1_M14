// Metadata value types and contract validation (TR-14/15). Portable, no platform headers.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace m14 {

struct VariantInfo { std::string id, label, rtspUri; };
struct ServiceInfo {
  std::string id;
  int number = 0;
  std::string name;
  std::vector<VariantInfo> variants;
};
struct CatalogueData {
  std::string revision, instance;
  int64_t epochUtcMs = 0;
  std::vector<ServiceInfo> services;  // ascending channel number
};
struct ProgrammeInfo { std::string occurrenceId, title; int64_t startUtcMs = 0, endUtcMs = 0; };
struct EpgData {
  std::string serviceId, instance;
  int64_t coverageStartUtcMs = 0, coverageEndUtcMs = 0, generatedAtUtcMs = 0;
  std::vector<ProgrammeInfo> programmes;
};
struct ClockSample { std::string instance; int64_t epochUtcMs = 0, livePositionUs = 0, serverUtcMs = 0; };

// Strict validation: nullopt + reason on any contract violation (schema or cross-record invariants).
std::optional<CatalogueData> parseCatalogue(const std::string& json, std::string* reason = nullptr);
std::optional<EpgData> parseEpg(const std::string& serviceId, const std::string& json, std::string* reason = nullptr);
std::optional<ClockSample> parseClock(const std::string& json, std::string* reason = nullptr);

}  // namespace m14
