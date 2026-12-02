// JNI bridge (TR-08): opaque jlong handle -> registry-owned SessionRuntime. JNI entry points copy JVM strings before
// returning, never retain local references, validate the handle; the control executor attaches to the JVM when it
// calls back; callbacks carry immutable JSON strings. No decision logic lives here.
#include <android/log.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <map>
#include <memory>
#include <mutex>
#include <sstream>

#include <nlohmann/json.hpp>

#include "session_runtime.hpp"

#define TAG "m14jni"
using namespace m14;
using nlohmann::json;
namespace {
JavaVM* gVm = nullptr;

std::string jstr(JNIEnv* e, jstring s) {
  if (!s) return "";
  const char* c = e->GetStringUTFChars(s, nullptr);
  std::string r = c ? c : "";
  if (c) e->ReleaseStringUTFChars(s, c);
  return r;
}

const char* stateName(State s) {
  switch (s) {
    case State::Idle: return "idle"; case State::Starting: return "starting"; case State::Live: return "live";
    case State::Rewind: return "rewind"; case State::Switching: return "switching"; case State::Recovering: return "recovering";
    case State::Unavailable: return "unavailable"; case State::Released: return "released";
  }
  return "?";
}

// IEventSink -> Kotlin callbacks (executes on the control executor thread).
class JniSink : public IEventSink {
 public:
  explicit JniSink(jobject cb) {
    JNIEnv* env = nullptr; gVm->GetEnv((void**)&env, JNI_VERSION_1_6);
    cb_ = env->NewGlobalRef(cb);
    jclass c = env->GetObjectClass(cb);
    mSnap_ = env->GetMethodID(c, "onSnapshot", "(Ljava/lang/String;)V");
    mCat_ = env->GetMethodID(c, "onCatalogue", "(Ljava/lang/String;Z)V");
    mEpg_ = env->GetMethodID(c, "onEpg", "(Ljava/lang/String;Ljava/lang/String;Z)V");
    mMeta_ = env->GetMethodID(c, "onMetadataStatus", "(Ljava/lang/String;)V");
    mPsi_ = env->GetMethodID(c, "onPsi", "(Ljava/lang/String;)V");
    mTrace_ = env->GetMethodID(c, "onTrace", "(Ljava/lang/String;)V");
    env->DeleteLocalRef(c);
  }
  ~JniSink() override {
    JNIEnv* env = nullptr; gVm->GetEnv((void**)&env, JNI_VERSION_1_6);
    if (env && cb_) env->DeleteGlobalRef(cb_);
  }
  void silence() { silent_ = true; }  // no callback after release

  void onPlayback(const Snapshot& s, float vol, bool muted) override {
    json j{{"state", stateName(s.state)}, {"generation", s.generation}, {"active", s.active ? json(*s.active) : json(nullptr)},
           {"quality", s.quality ? json(*s.quality == Quality::High ? "high" : "low") : json(nullptr)},
           {"mode", s.mode == Mode::Live ? "live" : "rewind"},
           {"presentedUs", s.presentedUs ? json(*s.presentedUs) : json(nullptr)}, {"delayUs", s.delayUs ? json(*s.delayUs) : json(nullptr)},
           {"error", int(s.error)}, {"notice", int(s.notice)}, {"noticeSeq", s.noticeSeq}, {"desired", s.desiredService}, {"volume", vol}, {"muted", muted}};
    call(mSnap_, j.dump());
  }
  void onCatalogue(const CatalogueData& c, const MetadataStatus& st) override {
    json j{{"revision", c.revision}, {"instance", c.instance}, {"epochUtcMs", c.epochUtcMs}, {"services", json::array()}};
    for (auto& s : c.services) {
      json v = json::array();
      for (auto& x : s.variants) v.push_back({{"id", x.id}, {"label", x.label}, {"rtspUri", x.rtspUri}});
      j["services"].push_back({{"id", s.id}, {"number", s.number}, {"name", s.name}, {"variants", v}});
    }
    call2(mCat_, j.dump(), st.catalogueStale);
  }
  void onEpg(const EpgData& e, bool stale) override {
    json j{{"instance", e.instance}, {"coverageStartUtcMs", e.coverageStartUtcMs}, {"coverageEndUtcMs", e.coverageEndUtcMs}, {"programmes", json::array()}};
    for (auto& p : e.programmes) j["programmes"].push_back({{"occurrenceId", p.occurrenceId}, {"title", p.title}, {"startUtcMs", p.startUtcMs}, {"endUtcMs", p.endUtcMs}});
    callEpg(e.serviceId, j.dump(), stale);
  }
  void onMetadataStatus(const MetadataStatus& st) override {
    call(mMeta_, json{{"catalogueAvailable", st.catalogueAvailable}, {"catalogueStale", st.catalogueStale}, {"error", st.error}}.dump());
  }
  void onPsi(uint64_t, const std::string&, const std::string& j) override { call(mPsi_, j); }
  void onTrace(const std::string& l) override { __android_log_print(ANDROID_LOG_INFO, "M14TRACE", "%s", l.c_str()); call(mTrace_, l); }

 private:
  struct Env { JNIEnv* env; bool attached; };
  Env env() {
    JNIEnv* e = nullptr; bool att = false;
    if (gVm->GetEnv((void**)&e, JNI_VERSION_1_6) != JNI_OK) { gVm->AttachCurrentThread(&e, nullptr); att = true; }
    return {e, att};
  }
  void done(Env& e) { if (e.env->ExceptionCheck()) e.env->ExceptionClear(); if (e.attached) gVm->DetachCurrentThread(); }
  void call(jmethodID m, const std::string& s) {
    if (silent_) return;
    auto e = env(); jstring js = e.env->NewStringUTF(s.c_str());
    e.env->CallVoidMethod(cb_, m, js); e.env->DeleteLocalRef(js); done(e);
  }
  void call2(jmethodID m, const std::string& s, bool b) {
    if (silent_) return;
    auto e = env(); jstring js = e.env->NewStringUTF(s.c_str());
    e.env->CallVoidMethod(cb_, m, js, jboolean(b)); e.env->DeleteLocalRef(js); done(e);
  }
  void callEpg(const std::string& svc, const std::string& body, bool stale) {
    if (silent_) return;
    auto e = env(); jstring a = e.env->NewStringUTF(svc.c_str()), b = e.env->NewStringUTF(body.c_str());
    e.env->CallVoidMethod(cb_, mEpg_, a, b, jboolean(stale)); e.env->DeleteLocalRef(a); e.env->DeleteLocalRef(b); done(e);
  }
  jobject cb_ = nullptr;
  jmethodID mSnap_ = nullptr, mCat_ = nullptr, mEpg_ = nullptr, mMeta_ = nullptr, mPsi_ = nullptr, mTrace_ = nullptr;
  std::atomic<bool> silent_{false};
};

struct Entry { std::unique_ptr<JniSink> sink; std::unique_ptr<SessionRuntime> rt; ANativeWindow* window = nullptr; };

// Registry-owned sessions; handles are opaque ids, never raw pointers.
std::mutex gMx;
std::map<jlong, std::shared_ptr<Entry>> gReg;
jlong gNext = 1;
std::shared_ptr<Entry> get(jlong h) { std::lock_guard<std::mutex> l(gMx); auto it = gReg.find(h); return it == gReg.end() ? nullptr : it->second; }
}  // namespace

extern "C" {
JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) { gVm = vm; return JNI_VERSION_1_6; }

JNIEXPORT jstring JNICALL Java_rs_m14_iptv_NativeBridge_coreSelfTest(JNIEnv* env, jclass) {
  const unsigned char v[] = {0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00};
  char b[96]; snprintf(b, sizeof b, "core ok crc=%08x", m14::mpegCrc32(v, sizeof v));
  return env->NewStringUTF(b);
}

JNIEXPORT jlong JNICALL Java_rs_m14_iptv_NativeBridge_nativeCreate(JNIEnv* env, jclass, jobject cb, jstring metadataBase, jstring dbPath,
                                                                    jstring sessionToken, jboolean softwareDecoders) {
  auto e = std::make_shared<Entry>();
  e->sink = std::make_unique<JniSink>(cb);
  SessionConfig cfg;
  cfg.metadataBase = jstr(env, metadataBase); cfg.dbPath = jstr(env, dbPath); cfg.sessionToken = jstr(env, sessionToken);
  cfg.gst.anchorBase = cfg.metadataBase;  // anchors are read through the REST process' read-only projection
  cfg.gst.clientPortStart = 5000;         // fixed client port pair (emulator UDP redirect, docs/ANDROID.md)
  cfg.gst.preferMediaCodec = !softwareDecoders;
  e->rt = std::make_unique<SessionRuntime>(cfg, *e->sink);
  std::lock_guard<std::mutex> l(gMx); jlong h = gNext++; gReg[h] = e; return h;
}
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeTune(JNIEnv* env, jclass, jlong h, jstring id) { std::string i = jstr(env, id); if (auto s = get(h)) s->rt->tune(i); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeRewind(JNIEnv*, jclass, jlong h, jint steps) { if (auto s = get(h)) s->rt->rewind(steps); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeSelectQuality(JNIEnv*, jclass, jlong h, jint q) { if (auto s = get(h)) s->rt->selectQuality(q == 0 ? Quality::High : Quality::Low); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeGoLive(JNIEnv*, jclass, jlong h) { if (auto s = get(h)) s->rt->goLive(); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeSetVolume(JNIEnv*, jclass, jlong h, jfloat v) { if (auto s = get(h)) s->rt->setVolume(v); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeSetMuted(JNIEnv*, jclass, jlong h, jboolean m) { if (auto s = get(h)) s->rt->setMuted(m); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeSetFrameworkGain(JNIEnv*, jclass, jlong h, jfloat g) { if (auto s = get(h)) s->rt->setFrameworkGain(g); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeRetryMetadata(JNIEnv*, jclass, jlong h) { if (auto s = get(h)) s->rt->retryMetadata(); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeRequestGuide(JNIEnv*, jclass, jlong h) { if (auto s = get(h)) s->rt->requestGuide(); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeSetSurface(JNIEnv* env, jclass, jlong h, jobject surface) {
  auto s = get(h); if (!s) return;
  ANativeWindow* w = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
  s->rt->setWindowHandle(reinterpret_cast<uintptr_t>(w));
  s->rt->setSurfaceAvailable(w != nullptr);  // null surface: presentation stops, success cannot be declared
  if (s->window) ANativeWindow_release(s->window);   // the previous reference is released on the owner path
  s->window = w;
}
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_nativeRelease(JNIEnv*, jclass, jlong h) {
  std::shared_ptr<Entry> s;
  { std::lock_guard<std::mutex> l(gMx); auto it = gReg.find(h); if (it == gReg.end()) return; s = it->second; gReg.erase(it); }
  s->sink->silence();   // no callback after release
  s->rt.reset();        // drains the executor and tears the pipeline down
  if (s->window) { ANativeWindow_release(s->window); s->window = nullptr; }
}
}
