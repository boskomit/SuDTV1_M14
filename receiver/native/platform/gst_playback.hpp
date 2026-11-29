// GStreamer playback adapter (TR-24,25,28,29,33). Implements IPlayback; no GStreamer types leak into the
// portable core. All pipeline state changes run on one GLib context thread (the pipeline owner).
//
//   rtspsrc(udp) -> rtpmp2tdepay -> tee
//     branch A: queue(2 MiB, leaky) -> appsink -> PsiWorker (project-owned PAT/PMT + PES PTS)
//     branch B: queue(500 ms) -> tsdemux -> h264parse|aacparse -> decodebin -> synchronized sinks
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include "m14/controller.hpp"
#include "m14/psi.hpp"
#include "http_get.hpp"

namespace m14 {

struct PlaybackEvents {
  virtual void onRendered(uint64_t gen, int64_t contentUs) = 0;
  virtual void onSample(uint64_t gen, int64_t contentUs) = 0;
  virtual void onFailed(uint64_t gen, ErrorCode code, const std::string& why) = 0;
  virtual void onPsi(uint64_t gen, const PsiResult&) = 0;
  virtual void onTrace(const std::string& line) = 0;  // TR-34 evidence line
  virtual ~PlaybackEvents() = default;
};

struct GstPlaybackConfig {
  std::string anchorBase;          // e.g. http://10.0.2.2:8081 (GET /v1/playback-anchors/{id})
  bool fakeSinks = false;          // host tests: no window/audio device
  int clientPortStart = 0;         // fixed RTP/RTCP client port pair (0: automatic)
  int latencyMs = 150;             // rtspsrc jitter latency (TR-24)
  bool preferMediaCodec = true;    // prefer Android MediaCodec video decoding; false demotes amc* (verified software fallback)
  bool mediaCodecAudio = false;    // MediaCodec AAC failed verification on the API 36 TV emulator image (Codec2 "failed config"): software AAC
  size_t psiQueueBytes = 2 << 20;  // parser queue limit (TR-25)
  uint64_t playbackQueueNs = 500000000;  // playback queue limit (TR-25)
  // Test instrumentation (TR-28/TC-I04): called at the frame's presentation instant with the decoded luma plane and the
  // content position the adapter estimated for it. Never used by the product path.
  std::function<void(uint64_t gen, int64_t contentUsEstimate, const uint8_t* luma, int width, int height, int stride, int64_t presentationMonoUs)> frameProbe;
  bool frameProbeAll = false;   // probe every frame instead of ~5 per second (A/V synchronization measurement)
  // Decoded audio (F32LE interleaved) with the pipeline-clock instant at which the first frame of the buffer is presented.
  std::function<void(uint64_t gen, int64_t presentationMonoUs, int rate, int channels, const float* samples, int frames)> audioProbe;
  std::function<HttpResult(const std::string& url, int timeoutMs, const std::atomic<bool>* cancel)> httpGet;  // default: libcurl
};

class GstPlayback : public IPlayback {
 public:
  GstPlayback(GstPlaybackConfig cfg, PlaybackEvents& ev);
  ~GstPlayback() override;
  void start(const PlaybackRequest& r) override;
  void cancel(uint64_t generation) override;
  void setGain(float gain) override;
  void setWindowHandle(uintptr_t handle);  // ANativeWindow* on Android; 0 detaches

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

}  // namespace m14
