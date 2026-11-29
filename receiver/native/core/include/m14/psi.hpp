// Project-owned MPEG-TS framing and PAT/PMT assembly (FR-10.*, TR-26/27).
// No library PSI parser is used. Portable C++17, no platform headers.
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace m14 {

struct EsInfo {
  uint8_t streamType;
  uint16_t pid;
  bool operator==(const EsInfo& o) const {
    return streamType == o.streamType && pid == o.pid;
  }
};

struct PsiResult {
  uint64_t generation = 0;
  std::string requestId, service, quality;   // stream attribution (TR-27)
  std::vector<std::pair<uint16_t, uint16_t>> programs;  // program -> PMT PID (excl. program 0)
  std::optional<uint16_t> networkPid;                   // program 0 entry, not a PMT mapping
  uint16_t selectedProgram = 0;
  uint16_t pcrPid = 0;
  std::vector<EsInfo> streams;
  uint8_t patVersion = 0;
  uint8_t pmtVersion = 0;
  std::string toJson() const;
};

struct PsiStats {
  uint64_t packets = 0, syncLoss = 0, tei = 0, continuityErrors = 0,
           duplicates = 0, crcErrors = 0, invalidSections = 0,
           sectionsAccepted = 0, overflowResets = 0;
};

// MPEG-2 CRC32 (poly 0x04C11DB7, init 0xFFFFFFFF, no reflection, no xorout).
uint32_t mpegCrc32(const uint8_t* data, size_t len);

class PsiAssembler {
 public:
  // maxBufferedBytes bounds per-PID partial section memory (TR-25).
  explicit PsiAssembler(uint64_t generation = 0, size_t maxPartialBytes = 4096);

  // Purge all partial state and results; stale data never crosses generations.
  void reset(uint64_t generation);
  // Attribute results to the operation that produced the stream (TR-27).
  void setContext(std::string requestId, std::string service, std::string quality);

  // Feed arbitrary-sized chunks of the received TS. Chunks need not be
  // 188-aligned; leftover bytes are retained for the next call.
  void feed(const uint8_t* data, size_t len);

  // Latest complete valid result, if any. Never set from invalid/incomplete data.
  const std::optional<PsiResult>& result() const { return result_; }
  const PsiStats& stats() const { return stats_; }
  uint64_t generation() const { return generation_; }

  // Report a discontinuity signalled externally (e.g. queue overflow): drops
  // partial sections and waits for the next tables.
  void signalDiscontinuity();

 private:
  struct PatSet {                       // multi-section PAT assembly (section_number/last_section_number)
    bool active = false; uint8_t version = 0, last = 0;
    std::map<uint8_t, std::vector<std::pair<uint16_t, uint16_t>>> parts;
    std::map<uint8_t, std::optional<uint16_t>> net;
  };
  struct PidState {
    std::vector<uint8_t> buf;
    bool active = false;       // a section start has been seen
    int lastCc = -1;
  };
  void handlePacket(const uint8_t* p);
  void handlePayload(uint16_t pid, bool pusi, const uint8_t* payload, size_t n);
  void appendAndExtract(uint16_t pid, PidState& st, const uint8_t* d, size_t n);
  bool tryEmit(uint16_t pid, PidState& st);
  void onSection(uint16_t pid, const uint8_t* sec, size_t len);
  void onPat(const uint8_t* sec, size_t len);
  void onPmt(const uint8_t* sec, size_t len);
  void maybePublish();

  uint64_t generation_;
  size_t maxPartial_;
  std::vector<uint8_t> residual_;
  std::map<uint16_t, PidState> pids_;
  PsiStats stats_;

  // PAT state
  bool havePat_ = false;
  uint8_t patVersion_ = 0;
  std::vector<std::pair<uint16_t, uint16_t>> patPrograms_;
  std::optional<uint16_t> patNetwork_;
  uint16_t selectedProgram_ = 0;
  uint16_t pmtPid_ = 0;
  // PMT state
  bool havePmt_ = false;
  uint8_t pmtVersion_ = 0;
  uint16_t pcrPid_ = 0;
  std::vector<EsInfo> es_;
  std::optional<PsiResult> result_;
  PatSet patSet_;
  std::string reqId_, svc_, qual_;
};

}  // namespace m14
