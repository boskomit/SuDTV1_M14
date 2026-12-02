// M14 streaming head-end: RTSP 1.0 control, MPEG-TS over RTP (PT 33, UDP unicast),
// server-side seeking on a shared broadcast timeline (TR-12,13,17-23).
// One non-shared media (session) per RTSP resource URI:
//   /v1/play/{serviceId}/{quality}/{requestId}/live
//   /v1/play/{serviceId}/{quality}/{requestId}/at/{targetUs}
// Read-only companion HTTP (loopback): GET /v1/clock, /v1/playback-anchors/{id}.
#include <gst/app/gstappsrc.h>
#include <gst/gst.h>
#include <gst/rtsp-server/rtsp-server.h>
extern "C" {
#include <libavformat/avformat.h>
}
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <fstream>
#include <mutex>
#include <nlohmann/json.hpp>
#include <sstream>
#include <thread>

#include "asset_index.hpp"
#include "config.hpp"
#include "m14/timeline.hpp"
#include "sha256.hpp"

using namespace m14;
using Clock = std::chrono::steady_clock;
using nlohmann::json;

namespace {
struct Globals {
  BroadcastConfig cfg;
  std::map<std::string, Timeline> timelines;  // per service
  std::string mediaDir, instance;
  int64_t epochUtcMs = 0;
  std::map<std::string, std::unique_ptr<AssetIndex>> indexes;  // key "<assetId>_<quality>", loaded once and hash-verified
  Clock::time_point epochSteady;
  std::atomic<int> activeSessions{0};
} G;

int64_t liveUs() { return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - G.epochSteady).count(); }
int64_t utcMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
void logf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void logf(const char* fmt, ...) {
  char b[512]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
  std::printf("[%lld us] %s\n", (long long)liveUs(), b); std::fflush(stdout);
}

// ---------- anchors (read-only observation) ----------
struct Anchor { json body; };
std::mutex amx;
std::map<std::string, json> anchors;
void publishAnchor(const std::string& id, json j) { std::lock_guard<std::mutex> l(amx); anchors[id] = std::move(j); }
void eraseAnchor(const std::string& id) { std::lock_guard<std::mutex> l(amx); anchors.erase(id); }

// ---------- session ----------
struct Session {
  std::string reqId, svc, quality;
  bool live = true;
  int64_t targetUs = 0;
  std::atomic<bool> stop{false}, started{false}, anchored{false}, playing{false};
  std::thread th;
  GstElement* vsrc = nullptr; GstElement* asrc = nullptr;
  int64_t actualStartUs = 0, effectiveUs = 0;

  ~Session() { shutdown(); }
  void shutdown() {
    stop = true;
    if (th.joinable()) th.join();
    if (vsrc) { gst_object_unref(vsrc); vsrc = nullptr; }
    if (asrc) { gst_object_unref(asrc); asrc = nullptr; }
  }
  void run();
};

struct OpenedAsset {
  AVFormatContext* fc = nullptr;
  int vi = -1, ai = -1;
  int64_t startTs = 0;  // AV_TIME_BASE units
  ~OpenedAsset() { if (fc) avformat_close_input(&fc); }
};

const AssetRef& assetRef(const ProgrammeCfg& p, const std::string& q) { return q == "high" ? p.high : p.low; }

bool openAsset(OpenedAsset& o, const ProgrammeCfg& pc, const std::string& q, std::string* err) {
  std::string path = G.mediaDir + "/" + assetRef(pc, q).path;
  if (avformat_open_input(&o.fc, path.c_str(), nullptr, nullptr) < 0) { *err = "open " + path; return false; }
  if (avformat_find_stream_info(o.fc, nullptr) < 0) { *err = "probe"; return false; }
  o.vi = av_find_best_stream(o.fc, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  o.ai = av_find_best_stream(o.fc, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
  if (o.vi < 0 || o.ai < 0) { *err = "streams"; return false; }
  // Asset-local time 0 is the first video frame (the prepared index and the burned timecode use the same base).
  AVStream* vs = o.fc->streams[o.vi];
  o.startTs = av_rescale_q(vs->start_time != AV_NOPTS_VALUE ? vs->start_time : o.fc->start_time, vs->time_base, AVRational{1, 1000000});
  return true;
}

void pushBuf(GstElement* src, const AVPacket* p, AVRational tb, int64_t startTs, int64_t assetGlobalStart, int64_t g0, int64_t r0) {
  auto toUs = [&](int64_t ts) { return av_rescale_q(ts, tb, AVRational{1, 1000000}) - startTs; };
  int64_t dts = (p->dts == AV_NOPTS_VALUE ? p->pts : p->dts), pts = (p->pts == AV_NOPTS_VALUE ? dts : p->pts);
  int64_t outPts = assetGlobalStart + toUs(pts) - g0 + r0;
  int64_t outDts = assetGlobalStart + toUs(dts) - g0 + r0;
  if (outPts < 0 || outDts < 0) return;
  GstBuffer* b = gst_buffer_new_allocate(nullptr, p->size, nullptr);
  gst_buffer_fill(b, 0, p->data, p->size);
  GST_BUFFER_PTS(b) = outPts * 1000;
  GST_BUFFER_DTS(b) = outDts * 1000;
  GST_BUFFER_DURATION(b) = p->duration > 0 ? av_rescale_q(p->duration, tb, AVRational{1, 1000000}) * 1000 : GST_CLOCK_TIME_NONE;
  if (!(p->flags & AV_PKT_FLAG_KEY)) GST_BUFFER_FLAG_SET(b, GST_BUFFER_FLAG_DELTA_UNIT);
  gst_app_src_push_buffer(GST_APP_SRC(src), b);
}

void Session::run() {
  const ServiceCfg* sc = G.cfg.find(svc);
  const Timeline& tl = G.timelines.at(svc);
  const int64_t D = tl.cycleDurationUs();
  const int64_t L = liveUs();
  const int64_t target = live ? L : targetUs;
  if (target < 0 || target > L) { logf("req=%s ERROR target %lld outside [0,%lld]", reqId.c_str(), (long long)target, (long long)L); return; }
  auto pos = tl.locate(target);
  int64_t cycle = pos->cycle; size_t idx = pos->programmeIndex;
  const int64_t r0 = 2000000;  // keeps DTS non-negative
  int64_t g0 = -1, indexedIdrUs = 0;
  Clock::time_point startWall;
  bool first = true, wallSet = false;
  const int64_t seekLocal = pos->assetOffsetUs;
  std::unique_ptr<OpenedAsset> cur = std::make_unique<OpenedAsset>(), nxt;
  size_t nxtIdx = 0; int64_t nxtCycle = 0;
  while (!stop) {
    std::string err;
    const ProgrammeCfg& pc = sc->programmes[idx];
    if (!cur->fc && !openAsset(*cur, pc, quality, &err)) { logf("req=%s ERROR %s", reqId.c_str(), err.c_str()); return; }
    OpenedAsset& oa = *cur;
    const int64_t assetGlobalStart = cycle * D + tl.prefixUs(idx);
    const int64_t assetEnd = assetGlobalStart + pc.durationUs;   // content past the configured duration is never sent
    if (first) {
      auto it = G.indexes.find(pc.assetId + "_" + quality);
      auto e = it != G.indexes.end() ? it->second->lookup(seekLocal) : std::nullopt;
      if (!e) { logf("req=%s ERROR no random access point for local %lld", reqId.c_str(), (long long)seekLocal); return; }
      AVStream* vs = oa.fc->streams[oa.vi];
      // Seek to the indexed IDR. The start that is reported (anchor) is taken from the first random-access packet that is
      // really sent, never from the index value (they are compared and any difference is logged).
      // Byte seek to the packet recorded in the index (TR-18 "seek location"): deterministic, always the greatest IDR <= target.
      (void)vs;
      if (av_seek_frame(oa.fc, -1, e->pos, AVSEEK_FLAG_BYTE) < 0) { logf("req=%s ERROR seek", reqId.c_str()); return; }
      indexedIdrUs = e->timeUs;
    }
    int sentEarly = 0;
    bool seenKey = !first;  // after seek, drop packets until the video IDR
    AVPacket* p = av_packet_alloc();
    while (!stop && av_read_frame(oa.fc, p) >= 0) {
      const bool isV = p->stream_index == oa.vi, isA = p->stream_index == oa.ai;
      if (!isV && !isA) { av_packet_unref(p); continue; }
      AVStream* st = oa.fc->streams[p->stream_index];
      if (!seenKey) {
        if (!(isV && (p->flags & AV_PKT_FLAG_KEY))) { av_packet_unref(p); continue; }
        seenKey = true;
        if (first) {
          const int64_t keyPts = p->pts == AV_NOPTS_VALUE ? p->dts : p->pts;
          const int64_t keyLocal = av_rescale_q(keyPts, st->time_base, AVRational{1, 1000000}) - oa.startTs;
          g0 = assetGlobalStart + keyLocal;
          actualStartUs = g0; effectiveUs = target;
          if (keyLocal != indexedIdrUs) logf("req=%s NOTE first IDR at %lld us differs from index %lld us", reqId.c_str(), (long long)keyLocal, (long long)indexedIdrUs);
          logf("req=%s svc=%s q=%s %s target=%lld asset=%s cycle=%lld idx=%zu idr=%lld actualStart=%lld",
               reqId.c_str(), svc.c_str(), quality.c_str(), live ? "LIVE" : "HIST", (long long)target,
               pc.assetId.c_str(), (long long)cycle, idx, (long long)keyLocal, (long long)g0);
          startWall = Clock::now();
        }
      }
      int64_t dts = (p->dts == AV_NOPTS_VALUE ? p->pts : p->dts);
      int64_t tUs = assetGlobalStart + av_rescale_q(dts, st->time_base, AVRational{1, 1000000}) - oa.startTs;
      if (tUs >= assetEnd) { av_packet_unref(p); break; }   // programme boundary on the shared timeline
      if (first && tUs < g0 - 200000 && isA) { av_packet_unref(p); continue; }
      // Open the next asset before the current one drains (no gap at the boundary).
      if (!nxt && assetEnd - tUs < 3000000) {
        nxtIdx = idx + 1; nxtCycle = cycle;
        if (nxtIdx >= sc->programmes.size()) { nxtIdx = 0; ++nxtCycle; }
        nxt = std::make_unique<OpenedAsset>(); std::string e2;
        if (!openAsset(*nxt, sc->programmes[nxtIdx], quality, &e2)) { logf("req=%s ERROR prefetch %s", reqId.c_str(), e2.c_str()); av_packet_unref(p); av_packet_free(&p); return; }
      }
      // gst-rtsp-server needs data to negotiate caps before PLAY; allow a tiny head start, then hold until PLAY.
      if (!playing && sentEarly >= 8) {
        while (!stop && !playing) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (stop) break;
      }
      if (playing && !wallSet) { startWall = Clock::now(); wallSet = true; }
      if (!playing) ++sentEarly;
      // Pace at 1x from the start instant: never sends content beyond the live edge.
      auto due = startWall + std::chrono::microseconds(std::max<int64_t>(0, tUs - g0));
      while (!stop && Clock::now() < due) std::this_thread::sleep_for(std::chrono::milliseconds(5));
      if (stop) break;
      pushBuf(isV ? vsrc : asrc, p, st->time_base, oa.startTs, assetGlobalStart, g0, r0);
      av_packet_unref(p);
    }
    av_packet_free(&p);
    first = false;
    if (stop) break;
    // cyclic playlist, no timeline reset
    if (nxt) { cur = std::move(nxt); idx = nxtIdx; cycle = nxtCycle; }
    else { cur = std::make_unique<OpenedAsset>(); if (++idx >= sc->programmes.size()) { idx = 0; ++cycle; } }
  }
}

// ---------- RTSP factory ----------
std::mutex smx;
std::map<std::string, std::unique_ptr<Session>> sessions;  // by object key

// Route validation with RTSP status codes. Never exposes filesystem paths; rejects stale instances and invalid targets.
GstRTSPStatusCode parsePath(const std::string& path, Session& s, std::string* why) {
  // /v1/play/{svc}/{q}/{req}/live | /v1/play/{svc}/{q}/{req}/at/{us}
  std::vector<std::string> p; std::stringstream ss(path); std::string t;
  while (std::getline(ss, t, '/')) if (!t.empty()) p.push_back(t);
  if (p.size() < 6 || p[0] != "v1" || p[1] != "play") { *why = "route"; return GST_RTSP_STS_NOT_FOUND; }
  s.svc = p[2]; s.quality = p[3]; s.reqId = p[4];
  if (!validToken(s.svc) || !validToken(s.reqId)) { *why = "token"; return GST_RTSP_STS_BAD_REQUEST; }
  if (s.quality != "high" && s.quality != "low") { *why = "unknown quality"; return GST_RTSP_STS_NOT_FOUND; }
  if (!G.cfg.find(s.svc)) { *why = "unknown service"; return GST_RTSP_STS_NOT_FOUND; }
  if (s.reqId.rfind(G.instance + ".", 0) != 0) { *why = "stale or foreign instance in request id"; return GST_RTSP_STS_NOT_FOUND; }
  if (p[5] == "live" && p.size() == 6) { s.live = true; return GST_RTSP_STS_OK; }
  if (p[5] == "at" && p.size() == 7) {
    char* e = nullptr; long long v = strtoll(p[6].c_str(), &e, 10);
    if (!*p[6].c_str() || *e) { *why = "target"; return GST_RTSP_STS_BAD_REQUEST; }
    if (v < 0 || v > liveUs()) { *why = "target outside available history"; return GST_RTSP_STS_INVALID_RANGE; }  // 457
    s.live = false; s.targetUs = v; return GST_RTSP_STS_OK;
  }
  *why = "route"; return GST_RTSP_STS_NOT_FOUND;
}

// Validated at DESCRIBE (preparation) and again at PLAY, as the profile requires (TR-20).
GstRTSPStatusCode preValidate(GstRTSPClient*, GstRTSPContext* ctx, gpointer) {
  if (!ctx || !ctx->uri) return GST_RTSP_STS_OK;
  Session tmp; std::string why;
  auto st = parsePath(ctx->uri->abspath ? ctx->uri->abspath : "", tmp, &why);
  if (st != GST_RTSP_STS_OK) logf("RTSP reject %d: %s (%s)", int(st), why.c_str(), ctx->uri->abspath ? ctx->uri->abspath : "?");
  return st;
}
// PLAY: validate again against the live edge using the session created at preparation (the PLAY context URI is the
// aggregate control URL, not the resource path).
GstRTSPStatusCode prePlay(GstRTSPClient*, GstRTSPContext* ctx, gpointer) {
  if (!ctx || !ctx->media) return GST_RTSP_STS_OK;
  GstElement* el = gst_rtsp_media_get_element(ctx->media);
  auto* s = static_cast<Session*>(g_object_get_data(G_OBJECT(el), "m14-session"));
  gst_object_unref(el);
  if (s && !s->live && (s->targetUs < 0 || s->targetUs > liveUs())) { logf("RTSP reject 457 at PLAY: target %lld beyond live", (long long)s->targetUs); return GST_RTSP_STS_INVALID_RANGE; }
  return GST_RTSP_STS_OK;
}
void onClientConnected(GstRTSPServer*, GstRTSPClient* c, gpointer) {
  g_signal_connect(c, "pre-describe-request", G_CALLBACK(preValidate), nullptr);
  g_signal_connect(c, "pre-play-request", G_CALLBACK(prePlay), nullptr);
}

typedef struct { GstRTSPMediaFactory parent; } M14Factory;
typedef struct { GstRTSPMediaFactoryClass parent; } M14FactoryClass;
G_DEFINE_TYPE(M14Factory, m14_factory, GST_TYPE_RTSP_MEDIA_FACTORY)

void sessionFree(gpointer p) {
  auto* s = static_cast<Session*>(p);
  std::string id = s->reqId;
  logf("req=%s session released", id.c_str());
  delete s;  // joins producer
  eraseAnchor(id);
  --G.activeSessions;
}

GstPadProbeReturn muxProbe(GstPad*, GstPadProbeInfo* info, gpointer user) {
  auto* s = static_cast<Session*>(user);
  if (s->anchored) return GST_PAD_PROBE_OK;
  GstBuffer* b = GST_PAD_PROBE_INFO_BUFFER(info);
  GstMapInfo m; if (!gst_buffer_map(b, &m, GST_MAP_READ)) return GST_PAD_PROBE_OK;
  for (gsize i = 0; i + 188 <= m.size; i += 188) {
    const guint8* p = m.data + i;
    int pid = ((p[1] & 0x1F) << 8) | p[2];
    if (p[0] != 0x47 || pid != G.cfg.videoPid || !(p[1] & 0x40)) continue;
    int off = 4; int afc = (p[3] >> 4) & 3;
    if (afc == 3) off = 5 + p[4]; else if (afc == 2) continue;
    if (off + 14 > 188 || p[off] != 0 || p[off + 1] != 0 || p[off + 2] != 1 || !(p[off + 7] & 0x80)) continue;
    const guint8* q = p + off + 9;
    uint64_t pts = (uint64_t((q[0] >> 1) & 7) << 30) | (uint64_t(q[1]) << 22) | (uint64_t(q[2] >> 1) << 15) | (uint64_t(q[3]) << 7) | (q[4] >> 1);
    json j{{"instanceId", G.instance}, {"serviceId", s->svc}, {"quality", s->quality}, {"requestId", s->reqId},
           {"requestedUs", s->live ? json(nullptr) : json(s->targetUs)}, {"effectiveUs", s->effectiveUs},
           {"actualStartUs", s->actualStartUs}, {"firstVideoPts90k", pts}, {"status", "ready"},
           {"clockMapping", "mpegts-video-pts-90k"}};
    publishAnchor(s->reqId, j);
    s->anchored = true;
    logf("req=%s anchor ready firstVideoPts90k=%llu", s->reqId.c_str(), (unsigned long long)pts);
    break;
  }
  gst_buffer_unmap(b, &m);
  return GST_PAD_PROBE_OK;
}

GstElement* factoryCreateElement(GstRTSPMediaFactory*, const GstRTSPUrl* url) {
  auto s = std::make_unique<Session>(); std::string why;
  if (parsePath(url->abspath ? url->abspath : "", *s, &why) != GST_RTSP_STS_OK) { logf("reject %s: %s", url->abspath ? url->abspath : "?", why.c_str()); return nullptr; }
  std::ostringstream d;
  d << "( appsrc name=vsrc is-live=true format=time block=false max-bytes=4000000 "
       "caps=video/x-h264,stream-format=byte-stream,alignment=au ! h264parse config-interval=-1 ! queue max-size-time=500000000 ! mux.sink_" << G.cfg.videoPid
    << " appsrc name=asrc is-live=true format=time block=false max-bytes=1000000 "
       "caps=audio/mpeg,mpegversion=4,stream-format=adts,rate=48000,channels=2 ! aacparse ! queue max-size-time=500000000 ! mux.sink_" << G.cfg.audioPid
    << " mpegtsmux name=mux alignment=7 ! identity name=tap ! rtpmp2tpay name=pay0 pt=33 )";
  GError* err = nullptr;
  GstElement* bin = gst_parse_launch(d.str().c_str(), &err);
  if (!bin) { logf("pipeline error %s", err ? err->message : "?"); if (err) g_error_free(err); return nullptr; }
  s->vsrc = gst_bin_get_by_name(GST_BIN(bin), "vsrc");
  s->asrc = gst_bin_get_by_name(GST_BIN(bin), "asrc");
  GstElement* tap = gst_bin_get_by_name(GST_BIN(bin), "tap");
  GstPad* sp = gst_element_get_static_pad(tap, "src");
  Session* raw = s.release();
  gst_pad_add_probe(sp, GST_PAD_PROBE_TYPE_BUFFER, muxProbe, raw, nullptr);
  gst_object_unref(sp); gst_object_unref(tap);
  ++G.activeSessions;
  raw->started = true;
  raw->th = std::thread([raw] { raw->run(); });
  g_object_set_data_full(G_OBJECT(bin), "m14-session", raw, sessionFree);
  logf("req=%s created (active=%d)", raw->reqId.c_str(), G.activeSessions.load());
  return bin;
}

void onNewState(GstRTSPMedia* media, gint state, gpointer) {
  if (state != GST_STATE_PLAYING) return;
  GstElement* el = gst_rtsp_media_get_element(media);
  auto* s = static_cast<Session*>(g_object_get_data(G_OBJECT(el), "m14-session"));
  if (s) s->playing = true;
  gst_object_unref(el);
}
void onUnprepared(GstRTSPMedia* media, gpointer) {
  GstElement* el = gst_rtsp_media_get_element(media);
  auto* s = static_cast<Session*>(g_object_get_data(G_OBJECT(el), "m14-session"));
  if (s) { logf("req=%s TEARDOWN/unprepare: stopping delivery", s->reqId.c_str()); s->stop = true; }
  gst_object_unref(el);
}
void onMediaConstructed(GstRTSPMediaFactory*, GstRTSPMedia* media, gpointer) {
  g_signal_connect(media, "new-state", G_CALLBACK(onNewState), nullptr);
  g_signal_connect(media, "unprepared", G_CALLBACK(onUnprepared), nullptr);
}
void m14_factory_class_init(M14FactoryClass* k) {
  GST_RTSP_MEDIA_FACTORY_CLASS(k)->create_element = factoryCreateElement;
}
void m14_factory_init(M14Factory*) {}

// Mount points that map every /v1/play/... resource URI to the single dynamic factory.
typedef struct { GstRTSPMountPoints parent; } M14Mounts;
typedef struct { GstRTSPMountPointsClass parent; } M14MountsClass;
G_DEFINE_TYPE(M14Mounts, m14_mounts, GST_TYPE_RTSP_MOUNT_POINTS)
gchar* mountsMakePath(GstRTSPMountPoints*, const GstRTSPUrl* url) {
  const char* p = url->abspath ? url->abspath : "";
  return g_strdup(strncmp(p, "/v1/play/", 9) == 0 ? "/v1/play" : p);
}
void m14_mounts_class_init(M14MountsClass* k) { GST_RTSP_MOUNT_POINTS_CLASS(k)->make_path = mountsMakePath; }
void m14_mounts_init(M14Mounts*) {}

// ---------- companion HTTP (loopback, read-only) ----------
void httpLoop(int port) {
  int s = socket(AF_INET, SOCK_STREAM, 0); int one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port); inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
  if (bind(s, (sockaddr*)&a, sizeof a) < 0 || listen(s, 16) < 0) { logf("http bind failed"); return; }
  for (;;) {
    int c = accept(s, nullptr, nullptr); if (c < 0) continue;
    char buf[2048]; ssize_t n = read(c, buf, sizeof buf - 1); if (n <= 0) { close(c); continue; }
    buf[n] = 0; std::string req(buf); std::string path = req.substr(req.find(' ') + 1); path = path.substr(0, path.find(' '));
    int code = 404; json body{{"code", "not_found"}, {"message", "unknown"}};
    if (path == "/v1/clock") { code = 200; body = {{"instance", G.instance}, {"epochUtcMs", G.epochUtcMs}, {"livePositionUs", liveUs()}, {"serverUtcMs", utcMs()}, {"activeSessions", G.activeSessions.load()}}; }
    else if (path.rfind("/v1/playback-anchors/", 0) == 0) {
      std::string id = path.substr(21); std::lock_guard<std::mutex> l(amx);
      auto it = anchors.find(id); if (it != anchors.end()) { code = 200; body = it->second; }
    }
    std::string b = body.dump();
    std::string r = "HTTP/1.1 " + std::to_string(code) + (code == 200 ? " OK" : " Not Found") + "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(b.size()) + "\r\nConnection: close\r\n\r\n" + b;
    (void)!write(c, r.data(), r.size()); close(c);
  }
}
// ---------- startup verification (TR-17/18): reject mismatched assets before serving ----------
bool verifyAssets() {
  bool ok = true;
  for (auto& svc : G.cfg.services) {
    for (auto& pc : svc.programmes) {
      std::map<std::string, int64_t> durations;
      for (const char* q : {"high", "low"}) {
        const std::string qs = q; const AssetRef& ref = assetRef(pc, qs);
        const std::string path = G.mediaDir + "/" + ref.path, idxPath = G.mediaDir + "/" + ref.index;
        std::string why;
        auto idx = AssetIndex::load(idxPath, path, &why);   // binds the index to the asset hash
        if (!idx) { logf("VERIFY FAIL %s_%s: index/asset: %s", pc.assetId.c_str(), q, why.c_str()); ok = false; continue; }
        { std::ifstream jf(idxPath); auto jj = nlohmann::json::parse(jf, nullptr, false);
          if (jj.is_discarded() || jj.value("assetHash", "") != ref.sha256) { logf("VERIFY FAIL %s_%s: index hash differs from run config", pc.assetId.c_str(), q); ok = false; continue; } }
        AVFormatContext* fc = nullptr;
        if (avformat_open_input(&fc, path.c_str(), nullptr, nullptr) < 0 || avformat_find_stream_info(fc, nullptr) < 0) { logf("VERIFY FAIL %s_%s: cannot open", pc.assetId.c_str(), q); ok = false; if (fc) avformat_close_input(&fc); continue; }
        int vi = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0), ai = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        bool good = vi >= 0 && ai >= 0;
        if (good) {
          auto* v = fc->streams[vi]->codecpar; auto* a = fc->streams[ai]->codecpar;
          // Ubuntu 22.04 ships the libavcodec API preceding AVChannelLayout.
#if LIBAVUTIL_VERSION_MAJOR >= 57
          const int audioChannels = a->ch_layout.nb_channels;
#else
          const int audioChannels = a->channels;
#endif
          good = v->codec_id == AV_CODEC_ID_H264 && v->format == AV_PIX_FMT_YUV420P && a->codec_id == AV_CODEC_ID_AAC && a->sample_rate == 48000 &&
                 audioChannels == 2 && fc->streams[vi]->id == G.cfg.videoPid && fc->streams[ai]->id == G.cfg.audioPid &&
                 (std::string(q) == "high" ? (v->width == 1280 && v->height == 720) : (v->width == 640 && v->height == 360));
        }
        const int64_t durUs = fc->duration;  // AV_TIME_BASE == microseconds
        if (!good) { logf("VERIFY FAIL %s_%s: codec/size/PID profile mismatch", pc.assetId.c_str(), q); ok = false; }
        if (durUs < pc.durationUs - 100000 || durUs > pc.durationUs + 1100000) { logf("VERIFY FAIL %s_%s: duration %lld us vs configured %lld us", pc.assetId.c_str(), q, (long long)durUs, (long long)pc.durationUs); ok = false; }
        durations[q] = durUs;
        avformat_close_input(&fc);
        G.indexes[pc.assetId + "_" + q] = std::make_unique<AssetIndex>(*idx);
      }
      if (durations.size() == 2 && llabs(durations["high"] - durations["low"]) > 100000) { logf("VERIFY FAIL %s: variants differ by more than 100 ms", pc.assetId.c_str()); ok = false; }  // NFR-15
    }
  }
  return ok;
}
}  // namespace

int main(int argc, char** argv) {
  std::string cfgPath = "run/broadcast.run.json"; int rtspPort = 8556, httpPort = 8081; bool verifyOnly = false;
  for (int i = 1; i < argc; ++i) {
    std::string k = argv[i];
    if (k == "--verify-only") { verifyOnly = true; continue; }
    if (i + 1 >= argc) break;
    std::string v = argv[++i];
    if (k == "--config") cfgPath = v;
    else if (k == "--rtsp-port") rtspPort = atoi(v.c_str()); else if (k == "--http-port") httpPort = atoi(v.c_str());
  }
  std::string why; auto c = BroadcastConfig::load(cfgPath, &why);
  if (!c) { std::fprintf(stderr, "usage: m14_streamd --config run.json [--rtsp-port N] [--http-port N] [--verify-only]  (%s)\n", why.c_str()); return 1; }
  G.cfg = *c; G.mediaDir = c->mediaDir; G.instance = c->instance; G.epochUtcMs = c->epochUtcMs;
  int64_t sinceEpochMs = utcMs() - G.epochUtcMs;
  if (sinceEpochMs < 0) { std::fprintf(stderr, "epoch in the future\n"); return 1; }
  G.epochSteady = Clock::now() - std::chrono::milliseconds(sinceEpochMs);
  for (auto& s : G.cfg.services) {
    std::vector<Programme> ps; for (auto& p : s.programmes) ps.push_back({p.assetId, p.durationUs});
    auto tl = Timeline::create(ps); if (!tl) { std::fprintf(stderr, "bad timeline %s\n", s.id.c_str()); return 1; }
    G.timelines.emplace(s.id, *tl);
  }
  av_log_set_level(AV_LOG_ERROR);
  if (!verifyAssets()) { std::fprintf(stderr, "asset verification failed; refusing to serve\n"); return 2; }
  logf("assets verified (%zu services)", G.cfg.services.size());
  if (verifyOnly) return 0;
  gst_init(&argc, &argv);
  std::thread(httpLoop, httpPort).detach();
  GstRTSPServer* server = gst_rtsp_server_new();
  gst_rtsp_server_set_service(server, std::to_string(rtspPort).c_str());
  GstRTSPMountPoints* mounts = GST_RTSP_MOUNT_POINTS(g_object_new(m14_mounts_get_type(), nullptr));
  gst_rtsp_server_set_mount_points(server, mounts);
  GstRTSPMediaFactory* f = GST_RTSP_MEDIA_FACTORY(g_object_new(m14_factory_get_type(), nullptr));
  gst_rtsp_media_factory_set_shared(f, FALSE);
  gst_rtsp_media_factory_set_protocols(f, GST_RTSP_LOWER_TRANS_UDP);
  gst_rtsp_media_factory_set_latency(f, 100);
  g_signal_connect(f, "media-constructed", G_CALLBACK(onMediaConstructed), nullptr);
  g_signal_connect(server, "client-connected", G_CALLBACK(onClientConnected), nullptr);
  gst_rtsp_mount_points_add_factory(mounts, "/v1/play", f);
  if (!gst_rtsp_server_attach(server, nullptr)) { std::fprintf(stderr, "cannot attach RTSP server\n"); return 1; }
  logf("m14_streamd up: rtsp=%d http(loopback)=%d instance=%s epochUtcMs=%lld", rtspPort, httpPort, G.instance.c_str(), (long long)G.epochUtcMs);
  g_main_loop_run(g_main_loop_new(nullptr, FALSE));
  return 0;
}
