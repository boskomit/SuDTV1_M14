// TC-U08 (bounded queue, overflow, generation, cancellation) and PTS fixtures (TC-I04 wrap fixture, TR-28).
#include <atomic>
#include <chrono>
#include <thread>
#include "check.hpp"
#include "psi_fixtures.hpp"
#include "m14/psi_worker.hpp"
using namespace m14; using namespace fx;

static Bytes goodStream(int& pcc, int& mcc, int vpid = 0x101) {
  Bytes t; app(t, packetize(0, pat({{1, 0x100}}), pcc)); app(t, packetize(0x100, pmt(1, vpid, {{0x1B, vpid}, {0x0F, vpid + 1}}), mcc)); return t;
}
static Bytes pesPacket(int pid, uint64_t pts, int& cc, bool sps = true) {
  Bytes pk(188, 0xFF); pk[0] = 0x47; pk[1] = 0x40 | (pid >> 8); pk[2] = pid & 0xFF; pk[3] = 0x10 | (cc++ & 0xF);
  uint8_t* p = &pk[4]; p[0] = 0; p[1] = 0; p[2] = 1; p[3] = 0xE0; p[4] = 0; p[5] = 0; p[6] = 0x80; p[7] = 0x80; p[8] = 5;
  p[9] = 0x21 | ((pts >> 29) & 0x0E); p[10] = (pts >> 22) & 0xFF; p[11] = 0x01 | ((pts >> 14) & 0xFE); p[12] = (pts >> 7) & 0xFF; p[13] = 0x01 | ((pts << 1) & 0xFE);
  const uint8_t nal[] = {0, 0, 0, 1, 0x09, 0xF0, 0, 0, 0, 1, uint8_t(sps ? 0x67 : 0x41), 0x42};   // AUD then SPS (IDR AU) or a P slice
  std::memcpy(p + 14, nal, sizeof nal);
  return pk;
}
template <class F> static bool waitFor(F f, int ms = 2000) { for (int i = 0; i < ms / 5; ++i) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(5)); } return false; }

int main() {
  {  // PTS unwrap across the 33-bit boundary and PES extraction
    const int64_t W = int64_t(1) << 33;
    CHECK(unwrapPts33(W - 90000, 90000) == W + 90000);       // wrap forward
    CHECK(unwrapPts33(W + 90000, W - 90000 + 0) == W - 90000 + 0 || unwrapPts33(W + 90000, uint64_t(W - 90000)) == W - 90000);  // slight reorder backwards
    CHECK(unwrapPts33(0, 12345) == 12345);
    int cc = 0; Bytes a = pesPacket(0x101, 324271919, cc), b = pesPacket(0x101, (uint64_t(1) << 33) - 10, cc), c = pesPacket(0x101, 100, cc);
    VideoPtsTracker t; t.reset();
    t.feed(a.data(), a.size());
    CHECK(t.firstPts() && *t.firstPts() == 324271919 && t.firstIdrPts() && *t.firstIdrPts() == 324271919);
    VideoPtsTracker w; w.reset(); w.feed(b.data(), b.size()); w.feed(c.data(), c.size());
    CHECK(w.firstPts() && *w.firstPts() == W - 10 && w.lastPts() && *w.lastPts() == W + 100);   // unwrapped monotonic
    VideoPtsTracker m; m.reset(); int c2 = 0;                              // join mid-GOP: P-slice PES first, IDR later
    Bytes pf = pesPacket(0x101, 1000, c2, false), ik = pesPacket(0x101, 91000, c2, true);
    m.feed(pf.data(), pf.size()); m.feed(ik.data(), ik.size());
    CHECK(m.firstPts() && *m.firstPts() == 1000 && m.firstIdrPts() && *m.firstIdrPts() == 91000);   // the decoder can only start at the SPS-led AU
    VideoPtsTracker o; o.reset(); Bytes other = pesPacket(0x101, 5, c2, true); other[4 + 3] = 0xC0;  // audio stream id: ignored
    o.feed(other.data(), other.size()); CHECK(!o.firstPts());
  }
  {  // worker: result attributed to the stream, first video PTS captured
    std::atomic<int> results{0}; std::atomic<int64_t> firstPts{-1}; std::atomic<uint64_t> gen{0};
    PsiWorker w(7, "req-9", "svcX", "low", 2 << 20, [&](uint64_t g, const PsiResult& r, std::optional<int64_t> p) { ++results; gen = g; if (p) firstPts = *p; (void)r; });
    int p = 0, m = 0, v = 0; Bytes s = goodStream(p, m); Bytes e = pesPacket(0x101, 4242, v); s.insert(s.end(), e.begin(), e.end());
    CHECK(w.push(s.data(), s.size()));
    CHECK(waitFor([&] { return w.result().has_value(); }));
    CHECK(w.result()->requestId == "req-9" && w.result()->service == "svcX" && w.result()->quality == "low" && w.result()->generation == 7);
    CHECK(waitFor([&] { return w.firstVideoPts().value_or(0) == 4242; }));
    CHECK(results >= 1 && gen == 7);
  }
  {  // bounded queue: a stalled consumer never blocks the producer; overflow resets partial state, parser recovers
    std::atomic<bool> release{false};
    PsiWorker w(1, "r", "s", "high", 8 * 1316, [&](uint64_t, const PsiResult&, std::optional<int64_t>) { while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(2)); });
    int p = 0, m = 0; Bytes good = goodStream(p, m);
    w.push(good.data(), good.size());                               // triggers callback that stalls the worker
    CHECK(waitFor([&] { return w.stats().pushedBytes > 0 && w.result().has_value(); }));
    Bytes junk(1316, 0x47); size_t dropped = 0; auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) if (!w.push(junk.data(), junk.size())) ++dropped;
    auto el = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    CHECK(el < 200);                                                // producer never blocked
    CHECK(dropped > 80 && w.stats().overflowEvents > 0 && w.stats().maxQueuedBytes <= 8 * 1316);  // bounded
    release = true;
    int p2 = p, m2 = m; Bytes again = goodStream(p2, m2);
    for (int i = 0; i < 50 && !waitFor([&] { return w.parserStats().sectionsAccepted >= 4; }, 100); ++i) w.push(again.data(), again.size());
    CHECK(w.parserStats().sectionsAccepted >= 4);                   // recovered after the discontinuity
  }
  {  // generation isolation: a new worker never inherits old evidence; stop() joins and discards pending data
    PsiWorker* w1 = new PsiWorker(1, "r1", "s", "high", 1 << 20, nullptr);
    int p = 0, m = 0; Bytes g = goodStream(p, m, 0x101); w1->push(g.data(), g.size());
    CHECK(waitFor([&] { return w1->result().has_value(); }));
    PsiWorker w2(2, "r2", "s", "high", 1 << 20, nullptr);
    CHECK(!w2.result().has_value());                                // fresh state per generation
    int p2 = 0, m2 = 0; Bytes g2 = goodStream(p2, m2, 0x201); w2.push(g2.data(), g2.size());
    CHECK(waitFor([&] { return w2.result().has_value(); }) && w2.result()->pcrPid == 0x201 && w1->result()->pcrPid == 0x101);
    delete w1;                                                      // destructor stops and joins (no leak/hang)
    w2.stop(); CHECK(!w2.push(g2.data(), g2.size()));               // stopped: refuses data
  }
  DONE();
}
