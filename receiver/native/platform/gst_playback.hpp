// GStreamer playback adapter (TR-24,25,28,29,33). Implements IPlayback; no
// GStreamer types leak into the portable core. All pipeline state changes run
// on one GLib context thread (the pipeline owner).
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "m14/controller.hpp"
#include "m14/psi.hpp"

namespace m14 {

struct PlaybackEvents {
  virtual void onRendered(uint64_t gen, int64_t contentUs) = 0;
  virtual void onSample(uint64_t gen, int64_t contentUs) = 0;
  virtual void onFailed(uint64_t gen, const std::string& why) = 0;
  virtual void onPsi(uint64_t gen, const PsiResult&) = 0;
  virtual void onLog(const std::string& line) = 0;
  virtual ~PlaybackEvents() = default;
};

struct GstPlaybackConfig {
  std::function<std::string(const std::string& service, Quality q)> rtspBase;  // no trailing slash
  std::string anchorBase;     // e.g. http://10.0.2.2:8081 (GET /v1/playback-anchors/{id})
  bool fakeSinks = false;     // host tests: no window/audio device
  int clientPortStart = 0;    // fixed RTP/RTCP client port pair (0: automatic)
  int latencyMs = 150;
  bool softwareDecoders = false;  // demote MediaCodec (amc*) so libav decoders are used (emulator fallback)
};

class GstPlayback : public IPlayback {
 public:
  GstPlayback(GstPlaybackConfig cfg, PlaybackEvents& ev);
  ~GstPlayback() override;
  void start(const PlaybackRequest& r) override;
  void cancel(uint64_t generation) override;
  void setGain(float gain);
  void setWindowHandle(uintptr_t handle);  // ANativeWindow* on Android; 0 detaches

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

}  // namespace m14
