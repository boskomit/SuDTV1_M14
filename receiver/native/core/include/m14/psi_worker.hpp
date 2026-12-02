// Bounded producer/consumer for the PSI branch (TR-25): the streaming thread only copies bounded chunks;
// a separate worker parses. Overflow never blocks playback: the chunk is dropped, partial sections are
// reset and a discontinuity is recorded (parser waits for the next tables).
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "m14/psi.hpp"
#include "m14/pts.hpp"

namespace m14 {

class PsiWorker {
 public:
  struct Stats { uint64_t pushedBytes = 0, droppedBytes = 0, overflowEvents = 0, maxQueuedBytes = 0; };
  using ResultFn = std::function<void(uint64_t generation, const PsiResult&, std::optional<int64_t> firstVideoPts)>;

  PsiWorker(uint64_t generation, std::string requestId, std::string service, std::string quality,
            size_t maxQueueBytes, ResultFn onResult);
  ~PsiWorker();  // stops and joins before members are destroyed
  PsiWorker(const PsiWorker&) = delete;
  PsiWorker& operator=(const PsiWorker&) = delete;

  // Non-blocking. Returns false if the chunk was dropped (queue full or stopped).
  bool push(const uint8_t* data, size_t len);
  void stop();  // wakes and joins the worker; idempotent

  Stats stats() const;
  uint64_t generation() const { return generation_; }
  std::optional<PsiResult> result() const;
  std::optional<int64_t> firstVideoPts() const;  // PTS of the first random-access (SPS-led) video PES observed in the received TS
  PsiStats parserStats() const;
  // Recent video PES PTS (90 kHz, unwrapped) in stream order with the absolute index of the first entry, plus the number
  // of video PES that preceded the packet in which the PMT completed (the demultiplexer starts after the PMT).
  std::vector<int64_t> videoPtsRecent(uint64_t* baseIndex, uint64_t* pesBeforePmt, bool* havePmt) const;

 private:
  void run();
  const uint64_t generation_;
  const size_t maxBytes_;
  ResultFn cb_;
  mutable std::mutex mx_;
  std::condition_variable cv_;
  std::deque<std::vector<uint8_t>> q_;
  size_t queued_ = 0;
  bool stop_ = false, discontinuity_ = false;
  Stats st_;
  PsiAssembler asm_;
  VideoPtsTracker pts_;
  std::string lastJson_;
  std::optional<PsiResult> res_;
  std::optional<int64_t> firstPts_;
  std::vector<int64_t> recentPts_;
  uint64_t recentBase_ = 0, pesBeforePmt_ = 0;
  bool havePmtMark_ = false;
  PsiStats pstats_;
  std::thread th_;
};

}  // namespace m14
