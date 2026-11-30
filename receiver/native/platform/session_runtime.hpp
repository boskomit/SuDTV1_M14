// SessionRuntime: wires the portable Receiver to the platform adapters (libcurl, SQLite, GStreamer) and owns the
// single control executor thread. Shared by the Android JNI bridge and the host driver (TR-03/TR-08/TR-33).
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "gst_playback.hpp"
#include "m14/receiver.hpp"

namespace m14 {

struct SessionConfig {
  std::string metadataBase;   // e.g. http://10.0.2.2:8080
  std::string dbPath;         // SQLite file (":memory:" allowed)
  std::string sessionToken;   // unique per session; part of every request id
  GstPlaybackConfig gst;
};

class SessionRuntime : private PlaybackEvents {
 public:
  SessionRuntime(SessionConfig cfg, IEventSink& sink);
  ~SessionRuntime();  // releases the receiver, drains the executor, tears the pipeline down

  // Thread-safe command entry points (posted to the control executor; none blocks on I/O).
  void tune(const std::string& serviceId);
  void rewind(int steps);
  void selectQuality(Quality q);
  void goLive();
  void setVolume(float v);
  void setMuted(bool m);
  void setFrameworkGain(float g);
  void setSurfaceAvailable(bool available);
  void setWindowHandle(uintptr_t h);
  void retryMetadata();
  void requestGuide();

 private:
  struct WallClock;
  void post(std::function<void()> f);
  void run();
  // PlaybackEvents (arrive on GLib/streaming threads)
  void onRendered(uint64_t g, int64_t c) override;
  void onSample(uint64_t g, int64_t c) override;
  void onFailed(uint64_t g, ErrorCode code, const std::string& why) override;
  void onPsi(uint64_t g, const PsiResult& r) override;
  void onTrace(const std::string& line) override;

  IEventSink& sink_;
  std::unique_ptr<WallClock> clock_;
  std::unique_ptr<ICache> cache_;
  std::unique_ptr<IMetadataClient> net_;
  std::unique_ptr<GstPlayback> pb_;
  std::unique_ptr<Receiver> rcv_;
  std::mutex mx_;
  std::condition_variable cv_;
  std::deque<std::function<void()>> q_;
  bool stop_ = false;
  std::thread th_;
};

}  // namespace m14
