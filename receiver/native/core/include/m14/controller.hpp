// Playback state machine and command arbitration (TR-29..32, design §6).
// Single-writer: all methods are called from one control executor. Time comes
// only from IClock; playback only through IPlayback (no platform types).
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace m14 {

enum class Quality { High, Low };
enum class Mode { Live, Rewind };
enum class State { Idle, Starting, Live, Rewind, Switching, Recovering, Unavailable, Released };
enum class OpKind { None, Zap, Rewind, Quality, GoLive, Recovery };
enum class ErrorCode { None, Timeout, PlaybackFailed, MediaLost, RestoreFailed, RtspRejected, NetworkTimeout, NoUsableMedia, InvalidAnchorOrTs, DecoderOrSurface };
enum class Notice { None, BoundaryReached, NoEarlierContent, TimingUnavailable };

struct PlaybackRequest {
  std::string requestId;   // "<instanceId>.<sessionToken>.<n>", globally unique per operation
  std::string instanceId;  // broadcast instance this request belongs to (stale anchors are rejected)
  std::string rtspBase;    // catalogue rtspUri prefix for (service, quality); filled by the Receiver before dispatch
  std::string service;
  Quality quality;
  Mode mode;
  std::optional<int64_t> targetUs;  // set for historical requests
  uint64_t generation;
};

struct IClock {
  virtual int64_t nowUs() const = 0;  // monotonic
  virtual ~IClock() = default;
};
struct IPlayback {
  virtual void start(const PlaybackRequest&) = 0;
  virtual void cancel(uint64_t generation) = 0;
  virtual void setGain(float gain) = 0;  // effective gain = mute ? 0 : volume * framework gain
  virtual ~IPlayback() = default;
};

struct ServiceEntry {
  std::string id;
  int number;
};

struct Snapshot {
  State state = State::Idle;
  uint64_t generation = 0;
  std::optional<std::string> active;
  std::optional<Quality> quality;
  Mode mode = Mode::Live;
  std::optional<int64_t> presentedUs;
  std::optional<int64_t> delayUs;  // only in Rewind mode
  ErrorCode error = ErrorCode::None;
  Notice notice = Notice::None;
  uint32_t noticeSeq = 0;   // increments every time a notice is raised, so a repeated notice is shown again
  std::string desiredService;
};

struct InitiationRecord {
  int64_t atUs;
  uint64_t generation;
  OpKind kind;
  std::string service;
  Quality quality;
  Mode mode;
  std::optional<int64_t> targetUs;
};

class Controller {
 public:
  static constexpr int64_t kMinZapGapUs = 500000;
  static constexpr int64_t kOpDeadlineUs = 10000000;
  static constexpr int64_t kMediaLossUs = 5000000;

  static constexpr int64_t kAnchorMaxAgeUs = 30000000;  // live reference older than this is not trusted (TR-16)

  Controller(IClock& clock, IPlayback& playback, std::string requestNamespace = "inst.s0");
  // Request-id namespace "<instanceId>.<sessionToken>"; instance id comes from the catalogue.
  void setRequestNamespace(std::string ns, std::string instanceId) { ns_ = std::move(ns); instance_ = std::move(instanceId); }

  // Catalogue is kept in ascending channel-number order.
  void setCatalogue(std::vector<ServiceEntry> services);
  // Server live position correlated to a client monotonic instant (TR-16).
  void setLiveAnchor(int64_t liveUs, int64_t atMonotonicUs);
  void clearLiveAnchor() { liveUs_.reset(); liveAtUs_.reset(); }
  // Surface lifecycle (TR-07): null surface prohibits success and suspends delivery; reattach resumes.
  void setSurfaceAvailable(bool available);
  bool surfaceAvailable() const { return surface_; }

  // --- viewer commands ---
  void zapNext();
  void zapPrevious();
  void zapNumber(int number);          // invalid number silently ignored
  void zapService(const std::string& id);
  void rewind(int64_t steps);          // confirmed rewind of steps*30 s
  void selectQuality(Quality q);
  void goLive();
  void release();

  // --- playback events (generation-tagged; stale ones are ignored) ---
  void onRendered(uint64_t generation, int64_t contentUs);
  void onFailed(uint64_t generation, ErrorCode code = ErrorCode::PlaybackFailed);
  void onMediaLost(uint64_t generation);
  void onPresentedSample(uint64_t generation, int64_t contentUs);

  // Drive timers: rate-limit expiry, operation deadlines, media loss watchdog.
  void tick();

  Snapshot snapshot() const;
  const std::vector<InitiationRecord>& initiations() const { return log_; }
  bool pending() const { return pendingKind_ != OpKind::None; }

 private:
  struct Stable {
    std::string service;
    Quality quality;
    Mode mode;
    int64_t presentedUs;  // content position (live: unused)
  };
  void requestZap(const std::string& id);
  void dispatchZap(int64_t commandUs);
  void initiate(OpKind kind, const std::string& service, Quality q, Mode m,
                std::optional<int64_t> target, int64_t deadlineUs);
  void fail(ErrorCode e);
  void attemptRestore(ErrorCode cause);
  std::optional<int64_t> presentedNow() const;
  std::optional<int64_t> liveNow() const;
  int indexOf(const std::string& id) const;

  IClock& clock_;
  IPlayback& pb_;
  std::string ns_;
  std::string instance_;
  bool surface_ = true;
  std::optional<Stable> suspended_;
  std::vector<ServiceEntry> cat_;
  State state_ = State::Idle;
  uint64_t gen_ = 0;
  std::optional<Stable> active_;     // last committed stable playback
  std::optional<Stable> previous_;   // snapshot kept for recovery of pending op
  OpKind pendingKind_ = OpKind::None;
  int64_t deadlineUs_ = 0;
  std::string pendingService_;
  Quality pendingQuality_ = Quality::High;
  Mode pendingMode_ = Mode::Live;
  std::optional<int64_t> pendingTarget_;
  std::string desired_;
  // zap rate limit
  std::optional<int64_t> lastZapInitUs_;
  std::optional<std::string> queuedZap_;
  int64_t queuedZapCommandUs_ = 0;
  // positions
  std::optional<int64_t> sampleContentUs_, sampleAtUs_;
  std::optional<int64_t> liveUs_, liveAtUs_;
  int64_t lastMediaUs_ = 0;
  Quality preferred_ = Quality::High;
  ErrorCode error_ = ErrorCode::None;
  Notice notice_ = Notice::None;
  uint32_t noticeSeq_ = 0;
  bool restoring_ = false;
  std::vector<InitiationRecord> log_;
};

}  // namespace m14
