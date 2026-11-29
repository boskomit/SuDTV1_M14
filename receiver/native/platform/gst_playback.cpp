#include "gst_playback.hpp"

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/base/gstbasesink.h>
#include <gst/video/videooverlay.h>

#include <chrono>
#include <sstream>

#include "http_get.hpp"
#include "m14/psi.hpp"

namespace m14 {

namespace {
struct Sess {
  std::weak_ptr<Sess> weakSelf;
  GstElement* vsink = nullptr;
  uint64_t gen = 0;
  PlaybackRequest req;
  GstElement* pipeline = nullptr;
  GstElement* volume = nullptr;
  GSource* busSource = nullptr;
  std::thread anchorThread;
  std::atomic<bool> stop{false};
  PsiAssembler psi;
  std::mutex mx;
  std::string lastPsiJson;
  // frame/anchor correlation (guarded by mx)
  bool anchorReady = false, haveFrame = false, renderedSent = false;
  int64_t actualStartUs = 0;
  int64_t pts0 = 0, lastPts = 0;
  int64_t lastSampleEmitUs = 0;
  uint64_t psiBytes = 0; int64_t lastStatUs = 0;
  bool videoLinked = false, audioLinked = false, scheduledOnce = false;
  int64_t lastScheduledPts = 0;
};
}  // namespace

struct GstPlayback::Impl {
  GstPlaybackConfig cfg;
  PlaybackEvents& ev;
  GMainContext* ctx = nullptr;
  GMainLoop* loop = nullptr;
  std::thread th;
  std::shared_ptr<Sess> cur;  // only touched on the GLib thread
  std::shared_ptr<std::atomic<bool>> closed = std::make_shared<std::atomic<bool>>(false);
  std::atomic<float> gain{1.0f};
  std::atomic<uintptr_t> window{0};

  Impl(GstPlaybackConfig c, PlaybackEvents& e) : cfg(std::move(c)), ev(e) {}

  void logf(const std::string& s) { ev.onLog(s); }

  // ---- teardown (GLib thread) ----
  void teardown(std::shared_ptr<Sess> s) {
    if (!s) return;
    s->stop = true;
    if (s->busSource) { g_source_destroy(s->busSource); g_source_unref(s->busSource); s->busSource = nullptr; }
    if (s->pipeline) {
      gst_element_set_state(s->pipeline, GST_STATE_NULL);  // rtspsrc sends TEARDOWN
      if (s->volume) gst_object_unref(s->volume);
      if (s->vsink) gst_object_unref(s->vsink);
      gst_object_unref(s->pipeline);
    }
    if (s->anchorThread.joinable()) s->anchorThread.join();
    s->pipeline = nullptr;
    logf("gen=" + std::to_string(s->gen) + " released");
  }

  // ---- presentation observation ----
  // A buffer reaching the sink pad is NOT presentation (TR-28). We schedule a callback on the
  // pipeline clock at the buffer's running time, i.e. at its scheduled render instant, and
  // report the frame only from there. Validated against visible timecode at the test gate.
  struct Pending { Impl* self; std::shared_ptr<Sess> s; std::shared_ptr<std::atomic<bool>> closed; int64_t pts; GstClockID id; };

  static void framePresented(Impl* self, const std::shared_ptr<Sess>& s, int64_t pts) {
    if (s->stop) return;
    if (!s->haveFrame) self->logf("gen=" + std::to_string(s->gen) + " first presented video frame pts_us=" + std::to_string(pts));
    int64_t content = 0; bool emitRender = false, emitSample = false;
    {
      std::lock_guard<std::mutex> l(s->mx);
      if (!s->haveFrame) { s->haveFrame = true; s->pts0 = pts; }
      s->lastPts = pts;
      if (!s->anchorReady) return;
      content = s->actualStartUs + (pts - s->pts0);
      if (!s->renderedSent) { s->renderedSent = true; emitRender = true; }
      int64_t nowUs = g_get_monotonic_time();
      if (nowUs - s->lastSampleEmitUs >= 200000) { s->lastSampleEmitUs = nowUs; emitSample = true; }
    }
    if (emitRender) self->ev.onRendered(s->gen, content);
    else if (emitSample) self->ev.onSample(s->gen, content);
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
    int64_t ptsUs = int64_t(GST_BUFFER_PTS(b) / 1000);
    // Throttle: first frame, then roughly every 200 ms of content.
    if (s->haveFrame && ptsUs - s->lastScheduledPts < 200000 && s->scheduledOnce) return GST_PAD_PROBE_OK;
    s->scheduledOnce = true; s->lastScheduledPts = ptsUs;
    GstElement* sink = s->vsink;
    GstClock* clk = gst_element_get_clock(sink);
    GstEvent* seg = gst_pad_get_sticky_event(pad, GST_EVENT_SEGMENT, 0);
    if (!clk || !seg) {
      if (clk) gst_object_unref(clk);
      if (seg) gst_event_unref(seg);
      framePresented(self, s, ptsUs);  // no clock yet (e.g. very first buffer): conservative immediate
      return GST_PAD_PROBE_OK;
    }
    const GstSegment* sg; gst_event_parse_segment(seg, &sg);
    GstClockTime rt = gst_segment_to_running_time(sg, GST_FORMAT_TIME, GST_BUFFER_PTS(b));
    gst_event_unref(seg);
    gint64 tsOff = 0;
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(sink), "ts-offset")) g_object_get(sink, "ts-offset", &tsOff, nullptr);
    GstClockTime when = gst_element_get_base_time(sink) + rt + (tsOff > 0 ? GstClockTime(tsOff) : 0);
    GstClockID id = gst_clock_new_single_shot_id(clk, when);
    auto* pend = new Pending{self, s, self->closed, ptsUs, id};
    if (gst_clock_id_wait_async(id, onClock, pend, nullptr) != GST_CLOCK_OK) { gst_clock_id_unref(id); delete pend; }
    gst_object_unref(clk);
    return GST_PAD_PROBE_OK;
  }

  // ---- callbacks (streaming threads) ----
  static GstFlowReturn onPsiSample(GstAppSink* sink, gpointer user) {
    auto* self = static_cast<Impl*>(static_cast<void**>(user)[0]);
    auto* s = static_cast<Sess*>(static_cast<void**>(user)[1]);
    GstSample* smp = gst_app_sink_pull_sample(sink);
    if (!smp) return GST_FLOW_OK;
    GstBuffer* b = gst_sample_get_buffer(smp);
    GstMapInfo m;
    if (gst_buffer_map(b, &m, GST_MAP_READ)) {
      std::optional<PsiResult> res;
      std::string js;
      {
        std::lock_guard<std::mutex> l(s->mx);
        s->psi.feed(m.data, m.size);
        s->psiBytes += m.size;
        if (g_get_monotonic_time() - s->lastStatUs > 2000000) {
          s->lastStatUs = g_get_monotonic_time();
          const auto& st = s->psi.stats();
          self->logf("gen=" + std::to_string(s->gen) + " rx bytes=" + std::to_string(s->psiBytes) + " ts_packets=" + std::to_string(st.packets) +
                     " syncLoss=" + std::to_string(st.syncLoss) + " cc=" + std::to_string(st.continuityErrors) + " crc=" + std::to_string(st.crcErrors));
        }
        if (s->psi.result()) { js = s->psi.result()->toJson(); if (js != s->lastPsiJson) { s->lastPsiJson = js; res = s->psi.result(); } }
      }
      if (res) self->ev.onPsi(s->gen, *res);
      gst_buffer_unmap(b, &m);
    }
    gst_sample_unref(smp);
    return GST_FLOW_OK;
  }

  static void onPadAdded(GstElement* dec, GstPad* pad, gpointer user) {
    auto* self = static_cast<Impl*>(static_cast<void**>(user)[0]);
    auto* s = static_cast<Sess*>(static_cast<void**>(user)[1]);
    GstCaps* caps = gst_pad_get_current_caps(pad);
    if (!caps) caps = gst_pad_query_caps(pad, nullptr);
    const gchar* name = gst_structure_get_name(gst_caps_get_structure(caps, 0));
    self->logf(std::string("gen=") + std::to_string(s->gen) + " decodebin pad " + name);
    GstElement* bin = GST_ELEMENT(gst_element_get_parent(dec));
    GError* err = nullptr;
    GstElement* chain = nullptr;
    if (g_str_has_prefix(name, "video/") && !s->videoLinked) {
      s->videoLinked = true;
      std::string desc = self->cfg.fakeSinks ? "videoconvert ! fakesink name=vsink sync=true"
                                             : "videoconvert ! glimagesink name=vsink";
      chain = gst_parse_bin_from_description(desc.c_str(), TRUE, &err);
      gst_bin_add(GST_BIN(bin), chain);
      gst_element_sync_state_with_parent(chain);
      { GstPad* sp = gst_element_get_static_pad(chain, "sink"); gst_pad_link(pad, sp); gst_object_unref(sp); }
      GstElement* vs = gst_bin_get_by_name(GST_BIN(bin), "vsink");
      s->vsink = vs;  // ref kept until teardown
      auto* ud = new void*[2]{self, s};  // small per-session leak, freed with process
      GstPad* sp = gst_element_get_static_pad(vs, "sink");
      gst_pad_add_probe(sp, GST_PAD_PROBE_TYPE_BUFFER, onVideoBuffer, ud, nullptr);
      gst_object_unref(sp);
    } else if (g_str_has_prefix(name, "audio/") && !s->audioLinked) {
      s->audioLinked = true;
      std::string desc = std::string("audioconvert ! audioresample ! volume name=vol ! ") +
                         (self->cfg.fakeSinks ? "fakesink sync=true" : "autoaudiosink");
      chain = gst_parse_bin_from_description(desc.c_str(), TRUE, &err);
      gst_bin_add(GST_BIN(bin), chain);
      gst_element_sync_state_with_parent(chain);
      { GstPad* sp = gst_element_get_static_pad(chain, "sink"); gst_pad_link(pad, sp); gst_object_unref(sp); }
      s->volume = gst_bin_get_by_name(GST_BIN(chain), "vol");
      if (s->volume) g_object_set(s->volume, "volume", double(self->gain.load()), nullptr);
    }
    if (err) { self->logf(std::string("chain error: ") + err->message); g_error_free(err); }
    gst_caps_unref(caps);
    gst_object_unref(bin);
  }

  static GstBusSyncReply onSync(GstBus*, GstMessage* msg, gpointer user) {
    auto* self = static_cast<Impl*>(user);
    if (gst_is_video_overlay_prepare_window_handle_message(msg)) {
      uintptr_t w = self->window.load();
      self->logf("prepare-window-handle: window=" + std::to_string(w) + " src=" + GST_OBJECT_NAME(GST_MESSAGE_SRC(msg)));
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
        GError* e = nullptr; gst_message_parse_error(msg, &e, nullptr);
        std::string w = e ? e->message : "error"; if (e) g_error_free(e);
        s->stop = true;
        self->ev.onFailed(s->gen, w);
        break;
      }
      case GST_MESSAGE_WARNING: {
        GError* e = nullptr; gchar* dbg = nullptr; gst_message_parse_warning(msg, &e, &dbg);
        self->logf(std::string("WARNING ") + GST_OBJECT_NAME(msg->src) + ": " + (e ? e->message : "?") + " | " + (dbg ? dbg : ""));
        if (e) g_error_free(e); g_free(dbg); break; }
      case GST_MESSAGE_STATE_CHANGED: {
        if (GST_MESSAGE_SRC(msg) == GST_OBJECT(s->pipeline)) {
          GstState o, n; gst_message_parse_state_changed(msg, &o, &n, nullptr);
          self->logf(std::string("pipeline state ") + gst_element_state_get_name(o) + " -> " + gst_element_state_get_name(n));
        }
        break; }
      case GST_MESSAGE_ELEMENT: {
        const GstStructure* st = gst_message_get_structure(msg);
        if (st) { gchar* t = gst_structure_to_string(st); self->logf(std::string("ELEMENT ") + t); g_free(t); }
        break; }
      case GST_MESSAGE_EOS: s->stop = true; self->ev.onFailed(s->gen, "unexpected EOS"); break;
      default: break;
    }
    return TRUE;
  }

  // ---- start (GLib thread) ----
  void doStart(const PlaybackRequest& r) {
    teardown(cur); cur.reset();
    auto sp = std::make_shared<Sess>();
    Sess* s = sp.get();
    s->weakSelf = sp;
    s->gen = r.generation; s->req = r; s->psi.reset(r.generation);
    cur = sp;
    std::ostringstream uri;
    uri << cfg.rtspBase(r.service, r.quality) << "/" << r.requestId
        << (r.mode == Mode::Live ? "/live" : "/at/" + std::to_string(r.targetUs.value_or(0)));
    std::ostringstream d;
    d << "rtspsrc name=src location=" << uri.str() << " protocols=udp latency=" << cfg.latencyMs;
    if (cfg.clientPortStart) d << " port-range=" << cfg.clientPortStart << "-" << (cfg.clientPortStart + 1);
    d << " ! rtpmp2tdepay ! tee name=t "
         "t. ! queue max-size-bytes=2097152 max-size-buffers=0 max-size-time=0 leaky=downstream ! appsink name=psi sync=false "
         "t. ! queue max-size-time=500000000 ! decodebin name=dec";
    GError* err = nullptr;
    s->pipeline = gst_parse_launch(d.str().c_str(), &err);
    if (!s->pipeline) { std::string w = err ? err->message : "parse"; if (err) g_error_free(err); ev.onFailed(r.generation, w); return; }
    auto* ud = new void*[2]{this, s};
    GstElement* psink = gst_bin_get_by_name(GST_BIN(s->pipeline), "psi");
    GstAppSinkCallbacks cb{}; cb.new_sample = onPsiSample;
    gst_app_sink_set_callbacks(GST_APP_SINK(psink), &cb, ud, nullptr);
    gst_object_unref(psink);
    GstElement* dec = gst_bin_get_by_name(GST_BIN(s->pipeline), "dec");
    g_signal_connect(dec, "pad-added", G_CALLBACK(onPadAdded), ud);
    gst_object_unref(dec);
    GstBus* bus = gst_element_get_bus(s->pipeline);
    gst_bus_set_sync_handler(bus, onSync, this, nullptr);
    s->busSource = gst_bus_create_watch(bus);
    g_source_set_callback(s->busSource, reinterpret_cast<GSourceFunc>(onBus), ud, nullptr);
    g_source_attach(s->busSource, ctx);
    gst_object_unref(bus);
    logf("gen=" + std::to_string(r.generation) + " start " + uri.str());
    if (gst_element_set_state(s->pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) { ev.onFailed(r.generation, "cannot play"); return; }
    // Anchor polling (read-only observation) within the operation deadline.
    s->anchorThread = std::thread([this, s] {
      const std::string url = cfg.anchorBase + "/v1/playback-anchors/" + s->req.requestId;
      for (int i = 0; i < 100 && !s->stop; ++i) {
        auto h = httpGet(url, 1000);
        if (h.status == 200) {
          auto p = h.body.find("\"actualStartUs\":");
          auto q = h.body.find("\"requestId\":\"" + s->req.requestId + "\"");
          if (p != std::string::npos && q != std::string::npos && h.body.find("\"status\":\"ready\"") != std::string::npos) {
            int64_t a = atoll(h.body.c_str() + p + 16);
            bool send = false; int64_t content = 0;
            { std::lock_guard<std::mutex> l(s->mx); s->actualStartUs = a; s->anchorReady = true;
              if (s->haveFrame && !s->renderedSent) { s->renderedSent = true; send = true; content = a + (s->lastPts - s->pts0); } }
            if (send && !s->stop) ev.onRendered(s->gen, content);
            return;
          }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
      }
    });
  }
};

GstPlayback::GstPlayback(GstPlaybackConfig cfg, PlaybackEvents& ev) : d_(new Impl(std::move(cfg), ev)) {
  gst_init(nullptr, nullptr);
  if (d_->cfg.softwareDecoders) {
    GList* l = gst_registry_get_feature_list(gst_registry_get(), GST_TYPE_ELEMENT_FACTORY);
    for (GList* i = l; i; i = i->next) {
      const gchar* n = gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(i->data));
      if (g_str_has_prefix(n, "amc")) gst_plugin_feature_set_rank(GST_PLUGIN_FEATURE(i->data), GST_RANK_NONE);
    }
    gst_plugin_feature_list_free(l);
    ev.onLog("MediaCodec (amc*) decoders demoted; using libav software decoders");
  }
  d_->ctx = g_main_context_new();
  d_->loop = g_main_loop_new(d_->ctx, FALSE);
  d_->th = std::thread([this] {
    g_main_context_push_thread_default(d_->ctx);
    g_main_loop_run(d_->loop);
    g_main_context_pop_thread_default(d_->ctx);
  });
}

GstPlayback::~GstPlayback() {
  struct A { Impl* d; };
  g_main_context_invoke(d_->ctx, [](gpointer p) -> gboolean { auto* d = static_cast<Impl*>(p); d->closed->store(true); d->teardown(d->cur); d->cur.reset(); g_main_loop_quit(d->loop); return FALSE; }, d_.get());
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
