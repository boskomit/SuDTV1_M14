#include "gst_playback.hpp"

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/videooverlay.h>

#include <chrono>
#include <mutex>
#include <sstream>
#include <thread>

#include <nlohmann/json.hpp>

#include "m14/psi_worker.hpp"

namespace m14 {
namespace {
struct Sess {
  std::weak_ptr<Sess> weakSelf;
  uint64_t gen = 0;
  PlaybackRequest req;
  GstElement* pipeline = nullptr;
  GstElement* vsink = nullptr;
  GstElement* volume = nullptr;
  GSource* busSource = nullptr;
  std::thread anchorThread;
  std::atomic<bool> stop{false};
  std::unique_ptr<PsiWorker> psi;
  std::mutex mx;
  // presentation/anchor correlation (guarded by mx)
  bool anchorReady = false, anchorInvalid = false, ptsValidated = false;
  bool haveFrame = false, renderedSent = false;
  int64_t actualStartUs = 0, anchorFirstPts = 0;
  int64_t pts0 = 0, lastPts = 0, lastSampleEmitUs = 0, lastScheduledPts = 0;
  bool scheduledOnce = false;
  uint64_t rxChunks = 0;
};

int64_t monoUs() { return g_get_monotonic_time(); }
}  // namespace

struct GstPlayback::Impl {
  GstPlaybackConfig cfg;
  PlaybackEvents& ev;
  GMainContext* ctx = nullptr;
  GMainLoop* loop = nullptr;
  std::thread th;
  std::shared_ptr<Sess> cur;  // GLib thread only
  std::shared_ptr<std::atomic<bool>> closed = std::make_shared<std::atomic<bool>>(false);
  std::atomic<float> gain{1.0f};
  std::atomic<uintptr_t> window{0};

  Impl(GstPlaybackConfig c, PlaybackEvents& e) : cfg(std::move(c)), ev(e) {
    if (!cfg.httpGet) cfg.httpGet = [](const std::string& u, int t, const std::atomic<bool>* c) { return httpGet(u, t, c); };
  }

  void trace(const Sess* s, const char* what, const std::string& extra = "") {
    std::ostringstream o;
    o << "TRACE t_us=" << monoUs() << " gen=" << (s ? s->gen : 0) << " ev=" << what;
    if (s) o << " req=" << s->req.requestId;
    if (!extra.empty()) o << " " << extra;
    ev.onTrace(o.str());
  }

  // Decide the typed error for a GStreamer failure (TR-32).
  static ErrorCode classify(GError* e, const std::string& dbg) {
    if (!e) return ErrorCode::PlaybackFailed;
    if (e->domain == GST_RESOURCE_ERROR) {
      if (dbg.find("404") != std::string::npos || dbg.find("Not Found") != std::string::npos || e->code == GST_RESOURCE_ERROR_NOT_FOUND || dbg.find("rejected") != std::string::npos)
        return ErrorCode::RtspRejected;
      if (dbg.find("imeout") != std::string::npos || e->code == GST_RESOURCE_ERROR_READ || e->code == GST_RESOURCE_ERROR_OPEN_READ) return ErrorCode::NetworkTimeout;
      return ErrorCode::RtspRejected;
    }
    if (e->domain == GST_STREAM_ERROR) {
      if (e->code == GST_STREAM_ERROR_DEMUX || e->code == GST_STREAM_ERROR_TYPE_NOT_FOUND) return ErrorCode::InvalidAnchorOrTs;
      return ErrorCode::DecoderOrSurface;
    }
    return ErrorCode::PlaybackFailed;
  }

  void teardown(std::shared_ptr<Sess> s) {
    if (!s) return;
    s->stop = true;
    if (s->busSource) { g_source_destroy(s->busSource); g_source_unref(s->busSource); s->busSource = nullptr; }
    if (s->pipeline) {
      gst_element_set_state(s->pipeline, GST_STATE_NULL);  // rtspsrc sends TEARDOWN; no more streaming threads after this
      if (s->volume) gst_object_unref(s->volume);
      if (s->vsink) gst_object_unref(s->vsink);
      gst_object_unref(s->pipeline);
      s->pipeline = nullptr; s->volume = nullptr; s->vsink = nullptr;
    }
    if (s->psi) s->psi->stop();  // joins the parser worker; pending data is flushed away
    if (s->anchorThread.joinable()) s->anchorThread.join();
    trace(s.get(), "cleanup", "pipeline released");
  }

  // ---- presentation observation (TR-28) ----
  // A buffer arriving at the sink pad is not presentation. The frame is reported from a callback on the
  // pipeline clock at its scheduled render instant. Validated against the visible timecode (host tests).
  struct Pending { Impl* self; std::shared_ptr<Sess> s; std::shared_ptr<std::atomic<bool>> closed; int64_t pts; };

  static void framePresented(Impl* self, const std::shared_ptr<Sess>& s, int64_t pts) {
    if (s->stop) return;
    int64_t content = 0; bool emitRender = false, emitSample = false;
    {
      std::lock_guard<std::mutex> l(s->mx);
      if (!s->haveFrame) { s->haveFrame = true; s->pts0 = pts; self->trace(s.get(), "first_frame", "pts_us=" + std::to_string(pts)); }
      s->lastPts = pts;
      if (!s->anchorReady || !s->ptsValidated) return;  // no success without a verified anchor/PTS mapping
      content = s->actualStartUs + (pts - s->pts0);
      if (!s->renderedSent) { s->renderedSent = true; emitRender = true; }
      const int64_t now = monoUs();
      if (now - s->lastSampleEmitUs >= 200000) { s->lastSampleEmitUs = now; emitSample = true; }
    }
    if (emitRender) self->ev.onRendered(s->gen, content);
    else if (emitSample) self->ev.onSample(s->gen, content);
  }

  // Both the anchor and the observed first video PES PTS must be present and consistent.
  static void tryValidate(Impl* self, const std::shared_ptr<Sess>& s) {
    bool fire = false; int64_t content = 0; bool invalid = false;
    {
      std::lock_guard<std::mutex> l(s->mx);
      if (s->ptsValidated || !s->anchorReady || !s->psi) return;
      auto first = s->psi->firstVideoPts();
      if (!first) return;
      const int64_t d = *first - s->anchorFirstPts;  // the receiver may join a little after the first PES, never before
      if (d < 0 || d > 90000) { invalid = true; s->anchorInvalid = true; }
      else {
        s->ptsValidated = true;
        self->trace(s.get(), "anchor_validated", "first_pts_delta_90k=" + std::to_string(d));
        if (s->haveFrame && !s->renderedSent) { s->renderedSent = true; fire = true; content = s->actualStartUs + (s->lastPts - s->pts0); }
      }
    }
    if (invalid) self->ev.onFailed(s->gen, ErrorCode::InvalidAnchorOrTs, "video PTS in received TS does not match the server anchor");
    else if (fire && !s->stop) self->ev.onRendered(s->gen, content);
  }

  static gboolean onClock(GstClock*, GstClockTime, GstClockID id, gpointer user) {
    auto* p = static_cast<Pending*>(user);
    if (!p->closed->load()) framePresented(p->self, p->s, p->pts);
    gst_clock_id_unref(id);
    delete p;
    return TRUE;
  }

  static GstPadProbeReturn onVideoBuffer(GstPad* pad, GstPadProbeInfo* info, gpointer user) {
    auto* self = static_cast<Impl*>(static_cast<void**>(user)[0]);
    auto* raw = static_cast<Sess*>(static_cast<void**>(user)[1]);
    std::shared_ptr<Sess> s = raw->weakSelf.lock();
    if (!s || s->stop) return GST_PAD_PROBE_OK;
    GstBuffer* b = GST_PAD_PROBE_INFO_BUFFER(info);
    if (!GST_BUFFER_PTS_IS_VALID(b)) return GST_PAD_PROBE_OK;
    const int64_t ptsUs = int64_t(GST_BUFFER_PTS(b) / 1000);
    if (s->scheduledOnce && ptsUs - s->lastScheduledPts < 200000) return GST_PAD_PROBE_OK;  // throttle to ~5 Hz
    s->scheduledOnce = true; s->lastScheduledPts = ptsUs;
    GstElement* sink = s->vsink;
    GstClock* clk = gst_element_get_clock(sink);
    GstEvent* seg = gst_pad_get_sticky_event(pad, GST_EVENT_SEGMENT, 0);
    if (!clk || !seg) {
      if (clk) gst_object_unref(clk);
      if (seg) gst_event_unref(seg);
      framePresented(self, s, ptsUs);
      tryValidate(self, s);
      return GST_PAD_PROBE_OK;
    }
    const GstSegment* sg; gst_event_parse_segment(seg, &sg);
    GstClockTime rt = gst_segment_to_running_time(sg, GST_FORMAT_TIME, GST_BUFFER_PTS(b));
    gst_event_unref(seg);
    gint64 tsOff = 0;
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(sink), "ts-offset")) g_object_get(sink, "ts-offset", &tsOff, nullptr);
    GstClockTime when = gst_element_get_base_time(sink) + rt + (tsOff > 0 ? GstClockTime(tsOff) : 0);
    GstClockID id = gst_clock_new_single_shot_id(clk, when);
    auto* pend = new Pending{self, s, self->closed, ptsUs};
    if (gst_clock_id_wait_async(id, onClock, pend, nullptr) != GST_CLOCK_OK) { gst_clock_id_unref(id); delete pend; }
    gst_object_unref(clk);
    tryValidate(self, s);
    return GST_PAD_PROBE_OK;
  }

  // ---- PSI branch: the streaming thread only copies a bounded chunk into the worker queue ----
  static GstFlowReturn onPsiSample(GstAppSink* sink, gpointer user) {
    auto* raw = static_cast<Sess*>(static_cast<void**>(user)[1]);
    GstSample* smp = gst_app_sink_pull_sample(sink);
    if (!smp) return GST_FLOW_OK;
    GstBuffer* b = gst_sample_get_buffer(smp);
    GstMapInfo m;
    if (gst_buffer_map(b, &m, GST_MAP_READ)) { if (raw->psi) raw->psi->push(m.data, m.size); gst_buffer_unmap(b, &m); }
    gst_sample_unref(smp);
    return GST_FLOW_OK;
  }

  // ---- demux pads: video/audio chains per TR-24 ----
  static void linkChain(GstElement* bin, GstPad* pad, GstElement* chain) {
    gst_bin_add(GST_BIN(bin), chain);
    gst_element_sync_state_with_parent(chain);
    GstPad* sp = gst_element_get_static_pad(chain, "sink");
    gst_pad_link(pad, sp);
    gst_object_unref(sp);
  }

  static void onDecodedPad(GstElement* dec, GstPad* pad, gpointer user) {
    auto* self = static_cast<Impl*>(static_cast<void**>(user)[0]);
    auto* s = static_cast<Sess*>(static_cast<void**>(user)[1]);
    GstCaps* caps = gst_pad_get_current_caps(pad);
    if (!caps) caps = gst_pad_query_caps(pad, nullptr);
    const gchar* name = gst_structure_get_name(gst_caps_get_structure(caps, 0));
    GstElement* bin = GST_ELEMENT(gst_element_get_parent(dec));
    GError* err = nullptr;
    if (g_str_has_prefix(name, "video/")) {
      // glimagesink is a bin that accepts system and GL memory, so MediaCodec direct rendering and software output both link.
      GstElement* chain = gst_parse_bin_from_description(self->cfg.fakeSinks ? "videoconvert ! fakesink name=vsink sync=true" : "glimagesink name=vsink", TRUE, &err);
      linkChain(bin, pad, chain);
      GstElement* vs = gst_bin_get_by_name(GST_BIN(bin), "vsink");
      s->vsink = vs;  // reference released in teardown
      auto* ud = new void*[2]{self, s};
      GstPad* sp = gst_element_get_static_pad(vs, "sink");
      gst_pad_add_probe(sp, GST_PAD_PROBE_TYPE_BUFFER, onVideoBuffer, ud, nullptr);
      gst_object_unref(sp);
      self->trace(s, "video_chain", std::string("decoder caps ") + name);
    } else if (g_str_has_prefix(name, "audio/")) {
      std::string d = std::string("audioconvert ! audioresample ! volume name=vol ! ") + (self->cfg.fakeSinks ? "fakesink sync=true" : "autoaudiosink");
      GstElement* chain = gst_parse_bin_from_description(d.c_str(), TRUE, &err);
      linkChain(bin, pad, chain);
      s->volume = gst_bin_get_by_name(GST_BIN(chain), "vol");
      if (s->volume) g_object_set(s->volume, "volume", double(self->gain.load()), nullptr);
    }
    if (err) { self->trace(s, "chain_error", err->message); g_error_free(err); }
    gst_caps_unref(caps);
    gst_object_unref(bin);
  }

  static void onDemuxPad(GstElement* demux, GstPad* pad, gpointer user) {
    auto* self = static_cast<Impl*>(static_cast<void**>(user)[0]);
    auto* s = static_cast<Sess*>(static_cast<void**>(user)[1]);
    GstCaps* caps = gst_pad_get_current_caps(pad);
    if (!caps) caps = gst_pad_query_caps(pad, nullptr);
    const gchar* name = gst_structure_get_name(gst_caps_get_structure(caps, 0));
    GstElement* bin = GST_ELEMENT(gst_element_get_parent(demux));
    const char* desc = nullptr;
    if (g_str_has_prefix(name, "video/x-h264")) desc = "h264parse ! decodebin name=vdec";
    else if (g_str_has_prefix(name, "audio/mpeg")) desc = "aacparse ! decodebin name=adec";
    if (desc) {
      GError* err = nullptr;
      GstElement* chain = gst_parse_bin_from_description(desc, TRUE, &err);
      linkChain(bin, pad, chain);
      GstElement* dec = gst_bin_get_by_name(GST_BIN(chain), g_str_has_prefix(name, "video") ? "vdec" : "adec");
      auto* ud = new void*[2]{self, s};
      g_signal_connect(dec, "pad-added", G_CALLBACK(onDecodedPad), ud);
      gst_object_unref(dec);
      self->trace(s, "demux_pad", name);
      if (err) g_error_free(err);
    }
    gst_caps_unref(caps);
    gst_object_unref(bin);
  }

  static void onRtspPad(GstElement*, GstPad*, gpointer user) {
    auto* self = static_cast<Impl*>(static_cast<void**>(user)[0]);
    auto* s = static_cast<Sess*>(static_cast<void**>(user)[1]);
    self->trace(s, "rtsp_response", "stream set up (SDP/SETUP/PLAY accepted)");
  }

  static GstBusSyncReply onSync(GstBus*, GstMessage* msg, gpointer user) {
    auto* self = static_cast<Impl*>(user);
    if (gst_is_video_overlay_prepare_window_handle_message(msg)) {
      uintptr_t w = self->window.load();
      if (w) gst_video_overlay_set_window_handle(GST_VIDEO_OVERLAY(GST_MESSAGE_SRC(msg)), w);
    }
    return GST_BUS_PASS;
  }

  static gboolean onBus(GstBus*, GstMessage* msg, gpointer user) {
    auto* self = static_cast<Impl*>(static_cast<void**>(user)[0]);
    auto* s = static_cast<Sess*>(static_cast<void**>(user)[1]);
    if (s->stop) return TRUE;
    switch (GST_MESSAGE_TYPE(msg)) {
      case GST_MESSAGE_ERROR: {
        GError* e = nullptr; gchar* dbg = nullptr; gst_message_parse_error(msg, &e, &dbg);
        std::string w = std::string(e ? e->message : "error") + " | " + (dbg ? dbg : "");
        ErrorCode code = classify(e, w);
        if (e) g_error_free(e);
        g_free(dbg);
        s->stop = true;
        self->ev.onFailed(s->gen, code, w);
        break;
      }
      case GST_MESSAGE_EOS: s->stop = true; self->ev.onFailed(s->gen, ErrorCode::NoUsableMedia, "unexpected EOS"); break;
      case GST_MESSAGE_WARNING: {
        GError* e = nullptr; gchar* dbg = nullptr; gst_message_parse_warning(msg, &e, &dbg);
        self->trace(s, "gst_warning", std::string(GST_OBJECT_NAME(msg->src)) + ": " + (e ? e->message : ""));
        if (e) g_error_free(e);
        g_free(dbg);
        break;
      }
      case GST_MESSAGE_STATE_CHANGED:
        if (GST_MESSAGE_SRC(msg) == GST_OBJECT(s->pipeline)) {
          GstState o, n; gst_message_parse_state_changed(msg, &o, &n, nullptr);
          self->trace(s, "pipeline_state", std::string(gst_element_state_get_name(o)) + "->" + gst_element_state_get_name(n));
        }
        break;
      default: break;
    }
    return TRUE;
  }

  void doStart(const PlaybackRequest& r) {
    teardown(cur); cur.reset();
    auto sp = std::make_shared<Sess>();
    Sess* s = sp.get();
    s->weakSelf = sp; s->gen = r.generation; s->req = r;
    cur = sp;
    s->psi = std::make_unique<PsiWorker>(r.generation, r.requestId, r.service, r.quality == Quality::High ? "high" : "low", cfg.psiQueueBytes,
        [this, s](uint64_t g, const PsiResult& res, std::optional<int64_t>) {
          trace(s, "parser_complete", "pcr_pid=" + std::to_string(res.pcrPid) + " streams=" + std::to_string(res.streams.size()));
          ev.onPsi(g, res);
          if (auto sh = s->weakSelf.lock()) tryValidate(this, sh);
        });
    std::ostringstream uri;
    uri << r.rtspBase << "/" << r.requestId << (r.mode == Mode::Live ? "/live" : "/at/" + std::to_string(r.targetUs.value_or(0)));
    std::ostringstream d;
    d << "rtspsrc name=src location=" << uri.str() << " protocols=udp latency=" << cfg.latencyMs;
    if (cfg.clientPortStart) d << " port-range=" << cfg.clientPortStart << "-" << (cfg.clientPortStart + 1);
    d << " ! rtpmp2tdepay ! tee name=t "
         "t. ! queue max-size-bytes=" << cfg.psiQueueBytes << " max-size-buffers=0 max-size-time=0 leaky=downstream ! appsink name=psi sync=false "
         "t. ! queue max-size-bytes=0 max-size-buffers=0 max-size-time=" << cfg.playbackQueueNs << " ! tsdemux name=d";
    GError* err = nullptr;
    s->pipeline = gst_parse_launch(d.str().c_str(), &err);
    if (!s->pipeline) { std::string w = err ? err->message : "parse"; if (err) g_error_free(err); ev.onFailed(r.generation, ErrorCode::DecoderOrSurface, w); return; }
    auto* ud = new void*[2]{this, s};
    GstElement* psink = gst_bin_get_by_name(GST_BIN(s->pipeline), "psi");
    GstAppSinkCallbacks cb{}; cb.new_sample = onPsiSample;
    gst_app_sink_set_callbacks(GST_APP_SINK(psink), &cb, ud, nullptr);
    gst_object_unref(psink);
    GstElement* demux = gst_bin_get_by_name(GST_BIN(s->pipeline), "d");
    g_signal_connect(demux, "pad-added", G_CALLBACK(onDemuxPad), ud);
    gst_object_unref(demux);
    GstElement* src = gst_bin_get_by_name(GST_BIN(s->pipeline), "src");
    g_signal_connect(src, "pad-added", G_CALLBACK(onRtspPad), ud);
    gst_object_unref(src);
    GstBus* bus = gst_element_get_bus(s->pipeline);
    gst_bus_set_sync_handler(bus, onSync, this, nullptr);
    s->busSource = gst_bus_create_watch(bus);
    g_source_set_callback(s->busSource, reinterpret_cast<GSourceFunc>(reinterpret_cast<void (*)()>(onBus)), ud, nullptr);
    g_source_attach(s->busSource, ctx);
    gst_object_unref(bus);
    trace(s, "rtsp_request", uri.str());
    if (gst_element_set_state(s->pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) { ev.onFailed(r.generation, ErrorCode::RtspRejected, "cannot play"); return; }
    // Anchor polling: read-only observation within the operation deadline (10 s).
    s->anchorThread = std::thread([this, s] {
      const std::string url = cfg.anchorBase + "/v1/playback-anchors/" + s->req.requestId;
      for (int i = 0; i < 100 && !s->stop; ++i) {
        HttpResult h = cfg.httpGet(url, 1000, &s->stop);
        if (h.status == 200) {
          auto j = nlohmann::json::parse(h.body, nullptr, false);
          bool good = !j.is_discarded() && j.value("status", "") == "ready" && j.value("requestId", "") == s->req.requestId &&
                      j.value("instanceId", "") == s->req.instanceId && j.value("serviceId", "") == s->req.service &&
                      j.value("quality", "") == (s->req.quality == Quality::High ? "high" : "low") && j.contains("actualStartUs") && j.contains("firstVideoPts90k");
          if (!good) { if (!s->stop) ev.onFailed(s->gen, ErrorCode::InvalidAnchorOrTs, "anchor does not match the request/instance"); return; }
          { std::lock_guard<std::mutex> l(s->mx); s->actualStartUs = j["actualStartUs"].get<int64_t>(); s->anchorFirstPts = j["firstVideoPts90k"].get<int64_t>(); s->anchorReady = true; }
          trace(s, "anchor", "actual_start_us=" + std::to_string(s->actualStartUs));
          if (auto sh = s->weakSelf.lock()) tryValidate(this, sh);
          return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
      }
    });
  }
};

GstPlayback::GstPlayback(GstPlaybackConfig cfg, PlaybackEvents& ev) : d_(new Impl(std::move(cfg), ev)) {
  gst_init(nullptr, nullptr);
  if (!d_->cfg.preferMediaCodec) {
    GList* l = gst_registry_get_feature_list(gst_registry_get(), GST_TYPE_ELEMENT_FACTORY);
    for (GList* i = l; i; i = i->next) {
      const gchar* n = gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(i->data));
      if (g_str_has_prefix(n, "amc")) gst_plugin_feature_set_rank(GST_PLUGIN_FEATURE(i->data), GST_RANK_NONE);
    }
    gst_plugin_feature_list_free(l);
    ev.onTrace("TRACE ev=decoder_policy software (MediaCodec amc* demoted)");
  } else ev.onTrace("TRACE ev=decoder_policy prefer MediaCodec, software fallback");
  d_->ctx = g_main_context_new();
  d_->loop = g_main_loop_new(d_->ctx, FALSE);
  d_->th = std::thread([this] {
    g_main_context_push_thread_default(d_->ctx);
    g_main_loop_run(d_->loop);
    g_main_context_pop_thread_default(d_->ctx);
  });
}

GstPlayback::~GstPlayback() {
  g_main_context_invoke(d_->ctx, [](gpointer p) -> gboolean {
    auto* d = static_cast<Impl*>(p);
    d->closed->store(true); d->teardown(d->cur); d->cur.reset(); g_main_loop_quit(d->loop); return FALSE; }, d_.get());
  if (d_->th.joinable()) d_->th.join();
  g_main_loop_unref(d_->loop);
  g_main_context_unref(d_->ctx);
}

void GstPlayback::start(const PlaybackRequest& r) {
  struct A { Impl* d; PlaybackRequest r; };
  auto* a = new A{d_.get(), r};
  g_main_context_invoke(d_->ctx, [](gpointer p) -> gboolean { auto* a = static_cast<A*>(p); a->d->doStart(a->r); delete a; return FALSE; }, a);
}

void GstPlayback::cancel(uint64_t gen) {
  struct A { Impl* d; uint64_t g; };
  auto* a = new A{d_.get(), gen};
  g_main_context_invoke(d_->ctx, [](gpointer p) -> gboolean {
    auto* a = static_cast<A*>(p);
    if (a->d->cur && a->d->cur->gen == a->g) { a->d->teardown(a->d->cur); a->d->cur.reset(); }
    delete a; return FALSE; }, a);
}

void GstPlayback::setGain(float g) {
  d_->gain = g;
  struct A { Impl* d; };
  auto* a = new A{d_.get()};
  g_main_context_invoke(d_->ctx, [](gpointer p) -> gboolean {
    auto* a = static_cast<A*>(p);
    if (a->d->cur && a->d->cur->volume) g_object_set(a->d->cur->volume, "volume", double(a->d->gain.load()), nullptr);
    delete a; return FALSE; }, a);
}

void GstPlayback::setWindowHandle(uintptr_t h) { d_->window = h; }

}  // namespace m14
