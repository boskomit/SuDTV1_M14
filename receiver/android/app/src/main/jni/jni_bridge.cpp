// JNI bridge: opaque jlong handle -> NativeSession (control executor + Controller + playback adapter).
// Rules (TR-08): copy JVM strings before returning, no local refs kept, worker attaches to the JVM,
// callbacks go to Kotlin as immutable JSON, release drains the executor.
#include <android/log.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>

#include "m14/controller.hpp"
#include "m14/psi.hpp"
#ifdef M14_WITH_GST
#include "gst_playback.hpp"
#endif

#define TAG "m14jni"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
using namespace m14;
namespace {
JavaVM* gVm = nullptr;

struct SteadyClock : IClock {
  int64_t nowUs() const override {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
};

struct NullPlayback : IPlayback {  // used when the build has no GStreamer: never renders
  void start(const PlaybackRequest& r) override { LOGI("NullPlayback start %s", r.requestId.c_str()); }
  void cancel(uint64_t) override {}
};

std::string jstr(JNIEnv* e, jstring s) {
  const char* c = e->GetStringUTFChars(s, nullptr);
  std::string r = c ? c : "";
  if (c) e->ReleaseStringUTFChars(s, c);
  return r;
}
std::string esc(const std::string& s) {
  std::string o; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; } return o;
}

class NativeSession
#ifdef M14_WITH_GST
    : public PlaybackEvents
#endif
{
 public:
  NativeSession(jobject cb, std::map<std::string, std::string> rtspBase, std::string anchorBase) : rtsp_(std::move(rtspBase)) {
    JNIEnv* env = nullptr; gVm->GetEnv((void**)&env, JNI_VERSION_1_6);
    cb_ = env->NewGlobalRef(cb);
    jclass c = env->GetObjectClass(cb);
    mSnap_ = env->GetMethodID(c, "onSnapshot", "(Ljava/lang/String;)V");
    mLog_ = env->GetMethodID(c, "onLog", "(Ljava/lang/String;)V");
    mPsi_ = env->GetMethodID(c, "onPsi", "(Ljava/lang/String;)V");
    env->DeleteLocalRef(c);
#ifdef M14_WITH_GST
    GstPlaybackConfig cfg;
    cfg.rtspBase = [this](const std::string& s, Quality q) { auto it = rtsp_.find(s + (q == Quality::High ? "/high" : "/low")); return it == rtsp_.end() ? std::string("rtsp://invalid") : it->second; };
    cfg.anchorBase = anchorBase;
    cfg.softwareDecoders = true;  // emulator image: MediaCodec path not verified (TR-24 fallback)
    cfg.clientPortStart = 5000;  // fixed pair so the emulator console can redirect UDP (see docs)
    gst_ = std::make_unique<GstPlayback>(cfg, *this);
    pb_ = gst_.get();
#else
    (void)anchorBase; pb_ = &null_;
#endif
    ctl_ = std::make_unique<Controller>(clock_, *pb_, "rcv");
    worker_ = std::thread([this] { run(); });
  }

  ~NativeSession() {
    post([this] { ctl_->release(); publish(true); });
    { std::lock_guard<std::mutex> l(mx_); stop_ = true; }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
#ifdef M14_WITH_GST
    gst_.reset();  // after Controller released: tears the pipeline down
#endif
    JNIEnv* env = nullptr; gVm->GetEnv((void**)&env, JNI_VERSION_1_6);
    if (env && cb_) env->DeleteGlobalRef(cb_);
  }

  void post(std::function<void()> f) { { std::lock_guard<std::mutex> l(mx_); q_.push_back(std::move(f)); } cv_.notify_one(); }

  void setCatalogue(std::vector<ServiceEntry> s) { post([this, s] { ctl_->setCatalogue(s); publish(); }); }
  void setLiveAnchor(int64_t liveUs, int64_t ageUs) { int64_t at = clock_.nowUs() - ageUs; post([this, liveUs, at] { ctl_->setLiveAnchor(liveUs, at); }); }
  void tune(std::string id) { post([this, id] { ctl_->zapService(id); publish(); }); }
  void rewind(int64_t n) { post([this, n] { ctl_->rewind(n); publish(); }); }
  void quality(int q) { post([this, q] { ctl_->selectQuality(q == 0 ? Quality::High : Quality::Low); publish(); }); }
  void goLive() { post([this] { ctl_->goLive(); publish(); }); }
  void volume(float v, bool muted) {
#ifdef M14_WITH_GST
    gst_->setGain(muted ? 0.f : v);
#else
    (void)v; (void)muted;
#endif
  }
  void surface(ANativeWindow* w) {
#ifdef M14_WITH_GST
    gst_->setWindowHandle(reinterpret_cast<uintptr_t>(w));
#else
    (void)w;
#endif
  }

#ifdef M14_WITH_GST
  void onRendered(uint64_t g, int64_t c) override { post([this, g, c] { ctl_->onRendered(g, c); publish(); }); }
  void onSample(uint64_t g, int64_t c) override { post([this, g, c] { ctl_->onPresentedSample(g, c); }); }
  void onFailed(uint64_t g, const std::string& w) override { jlog("failed: " + w); post([this, g] { ctl_->onFailed(g); publish(); }); }
  void onPsi(uint64_t g, const PsiResult& r) override { std::string j = r.toJson(); jcall(mPsi_, j); (void)g; }
  void onLog(const std::string& s) override { jlog(s); }
#endif

 private:
  void jcall(jmethodID m, const std::string& s) {
    JNIEnv* env = nullptr;
    bool attached = false;
    if (gVm->GetEnv((void**)&env, JNI_VERSION_1_6) != JNI_OK) { gVm->AttachCurrentThread(&env, nullptr); attached = true; }
    jstring js = env->NewStringUTF(s.c_str());
    env->CallVoidMethod(cb_, m, js);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(js);
    if (attached) gVm->DetachCurrentThread();
  }
  void jlog(const std::string& s) { LOGI("%s", s.c_str()); jcall(mLog_, s); }

  static const char* stateName(State s) {
    switch (s) { case State::Idle: return "idle"; case State::Starting: return "starting"; case State::Live: return "live";
      case State::Rewind: return "rewind"; case State::Switching: return "switching"; case State::Recovering: return "recovering";
      case State::Unavailable: return "unavailable"; case State::Released: return "released"; } return "?";
  }
  void publish(bool force = false) {
    Snapshot s = ctl_->snapshot();
    std::ostringstream o;
    o << "{\"state\":\"" << stateName(s.state) << "\",\"generation\":" << s.generation
      << ",\"active\":" << (s.active ? "\"" + esc(*s.active) + "\"" : "null")
      << ",\"quality\":" << (s.quality ? (*s.quality == Quality::High ? "\"high\"" : "\"low\"") : "null")
      << ",\"mode\":\"" << (s.mode == Mode::Live ? "live" : "rewind") << "\""
      << ",\"presentedUs\":" << (s.presentedUs ? std::to_string(*s.presentedUs) : "null")
      << ",\"delayUs\":" << (s.delayUs ? std::to_string(*s.delayUs) : "null")
      << ",\"error\":" << int(s.error) << ",\"notice\":" << int(s.notice)
      << ",\"desired\":\"" << esc(s.desiredService) << "\"}";
    std::string j = o.str();
    if (!force && j == last_) return;
    last_ = j;
    jcall(mSnap_, j);
  }

  void run() {
    JNIEnv* env = nullptr; gVm->AttachCurrentThread(&env, nullptr);
    auto lastPub = std::chrono::steady_clock::now();
    for (;;) {
      std::function<void()> f;
      {
        std::unique_lock<std::mutex> l(mx_);
        cv_.wait_for(l, std::chrono::milliseconds(50), [this] { return stop_ || !q_.empty(); });
        if (!q_.empty()) { f = std::move(q_.front()); q_.pop_front(); }
        else if (stop_) break;
      }
      if (f) f();
      ctl_->tick();
      auto now = std::chrono::steady_clock::now();
      if (now - lastPub >= std::chrono::milliseconds(500)) { lastPub = now; publish(); }
      else if (!f) publish();
    }
    gVm->DetachCurrentThread();
  }

  SteadyClock clock_;
  NullPlayback null_;
  std::map<std::string, std::string> rtsp_;
  jobject cb_ = nullptr;
  jmethodID mSnap_ = nullptr, mLog_ = nullptr, mPsi_ = nullptr;
#ifdef M14_WITH_GST
  std::unique_ptr<GstPlayback> gst_;
#endif
  IPlayback* pb_ = nullptr;
  std::unique_ptr<Controller> ctl_;
  std::thread worker_;
  std::mutex mx_;
  std::condition_variable cv_;
  std::deque<std::function<void()>> q_;
  bool stop_ = false;
  std::string last_;
};

// Registry-owned sessions; handles are opaque ids, never raw pointers.
std::mutex gRegMx;
std::map<jlong, std::shared_ptr<NativeSession>> gReg;
jlong gNext = 1;
std::shared_ptr<NativeSession> get(jlong h) { std::lock_guard<std::mutex> l(gRegMx); auto it = gReg.find(h); return it == gReg.end() ? nullptr : it->second; }
}  // namespace

extern "C" {
JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) { gVm = vm; return JNI_VERSION_1_6; }

JNIEXPORT jstring JNICALL Java_rs_m14_iptv_NativeBridge_coreSelfTest(JNIEnv* env, jclass) {
  const unsigned char v[] = {0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00};
  char b[96]; snprintf(b, sizeof b, "core ok crc=%08x gst=%s", m14::mpegCrc32(v, sizeof v),
#ifdef M14_WITH_GST
    "yes"
#else
    "no"
#endif
  );
  return env->NewStringUTF(b);
}

// rtspMap: lines "serviceId/quality=rtspBase".
JNIEXPORT jlong JNICALL Java_rs_m14_iptv_NativeBridge_create(JNIEnv* env, jclass, jobject cb, jstring rtspMap, jstring anchorBase) {
  std::map<std::string, std::string> m;
  std::stringstream ss(jstr(env, rtspMap)); std::string line;
  while (std::getline(ss, line)) { auto e = line.find('='); if (e != std::string::npos) m[line.substr(0, e)] = line.substr(e + 1); }
  auto s = std::make_shared<NativeSession>(cb, m, jstr(env, anchorBase));
  std::lock_guard<std::mutex> l(gRegMx); jlong h = gNext++; gReg[h] = s; return h;
}
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_setCatalogue(JNIEnv* env, jclass, jlong h, jobjectArray ids, jintArray nums) {
  auto s = get(h); if (!s) return;
  jsize n = env->GetArrayLength(ids); std::vector<ServiceEntry> v;
  jint* nn = env->GetIntArrayElements(nums, nullptr);
  for (jsize i = 0; i < n; ++i) { auto js = (jstring)env->GetObjectArrayElement(ids, i); v.push_back({jstr(env, js), nn[i]}); env->DeleteLocalRef(js); }
  env->ReleaseIntArrayElements(nums, nn, JNI_ABORT);
  s->setCatalogue(std::move(v));
}
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_setLiveAnchor(JNIEnv*, jclass, jlong h, jlong liveUs, jlong ageUs) { if (auto s = get(h)) s->setLiveAnchor(liveUs, ageUs); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_tune(JNIEnv* env, jclass, jlong h, jstring id) { std::string i = jstr(env, id); if (auto s = get(h)) s->tune(i); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_rewind(JNIEnv*, jclass, jlong h, jint steps) { if (auto s = get(h)) s->rewind(steps); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_selectQuality(JNIEnv*, jclass, jlong h, jint q) { if (auto s = get(h)) s->quality(q); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_goLive(JNIEnv*, jclass, jlong h) { if (auto s = get(h)) s->goLive(); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_setVolume(JNIEnv*, jclass, jlong h, jfloat v, jboolean muted) { if (auto s = get(h)) s->volume(v, muted); }
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_setSurface(JNIEnv* env, jclass, jlong h, jobject surface) {
  auto s = get(h); if (!s) return;
  ANativeWindow* w = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
  s->surface(w);  // adapter holds the pointer; released on next call / release
}
JNIEXPORT void JNICALL Java_rs_m14_iptv_NativeBridge_release(JNIEnv*, jclass, jlong h) {
  std::shared_ptr<NativeSession> s;
  { std::lock_guard<std::mutex> l(gRegMx); auto it = gReg.find(h); if (it == gReg.end()) return; s = it->second; gReg.erase(it); }
  s.reset();  // destructor drains the executor and tears the pipeline down
}
}
