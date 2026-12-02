// Receiver: the DTV-middleware facade (design section 2). Owns the playback controller, the metadata
// repository and clock correlation; all methods are called from the single control executor.
#pragma once
#include <memory>
#include "m14/ports.hpp"
#include "m14/repository.hpp"

namespace m14 {

class Receiver {
 public:
  static constexpr int64_t kClockPeriodUs = 10LL * 1000000;   // TR-16 initial sampling period
  static constexpr int64_t kMaxClockRttUs = 500000;           // TR-16 initial RTT rejection threshold
  static constexpr int64_t kClockRetryUs = 2LL * 1000000;     // retry while no valid reference exists

  Receiver(IWallClock& clock, IMetadataClient& net, ICache& cache, IPlayback& playback, IEventSink& sink,
           std::string sessionToken);
  ~Receiver();

  void start();
  void release();

  // Viewer commands (arrive via the TIF session)
  void tune(const std::string& serviceId);
  void rewind(int64_t steps);
  void selectQuality(Quality q);
  void goLive();
  void setVolume(float v);
  void setMuted(bool m);
  void setFrameworkGain(float g);
  void setSurfaceAvailable(bool a);
  void retryMetadata();
  void requestGuide();

  // Events from the platform adapters (marshalled onto the control executor by the caller)
  void onMetadataResponse(const MetaResponse& r);
  void onRendered(uint64_t gen, int64_t contentUs);
  void onSample(uint64_t gen, int64_t contentUs);
  void onFailed(uint64_t gen, ErrorCode code);
  void onPsi(uint64_t gen, const PsiResult& r);

  void tick();

  const ServiceRepository& repository() const { return *repo_; }
  Snapshot snapshot() const { return ctl_->snapshot(); }

 private:
  struct RepoSink;
  struct ResolvingPlayback;
  void publish(bool force);
  void trace(const char* ev, uint64_t gen, const std::string& extra = "");
  void sampleClock();
  void applyGain();
  void onCatalogueChanged();

  IWallClock& clock_;
  IMetadataClient& net_;
  IEventSink& sink_;
  IPlayback& pb_;
  std::string token_;
  std::unique_ptr<RepoSink> repoSink_;
  std::unique_ptr<ResolvingPlayback> resolving_;
  std::unique_ptr<ServiceRepository> repo_;
  std::unique_ptr<Controller> ctl_;
  std::string instance_;
  std::string revision_;
  float volume_ = 0.7f, framework_ = 1.0f;
  bool muted_ = false;
  bool released_ = false;
  uint64_t clockToken_ = 0;
  uint64_t nextClockToken_ = 1ull << 62;
  int64_t lastClockReqMono_ = 0;
  bool haveValidClock_ = false;
  int64_t lastPublishMono_ = 0;
  std::string lastKey_;
  uint64_t lastPsiGen_ = 0;
  int64_t lastSampleMono_ = 0, lastPositionTraceMono_ = 0;
  uint64_t lastSampleGen_ = 0;
};

}  // namespace m14
