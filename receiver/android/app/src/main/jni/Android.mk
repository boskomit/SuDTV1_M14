# ndk-build is used because the GStreamer Android SDK ships its integration as ndk-build makefiles.
# NOTE: make does not support spaces in paths; build through scripts/build_android.sh (space-free mirror).
LOCAL_PATH := $(call my-dir)
NATIVE := ../../../../../native
TP := ../../../../../../third_party

ifndef M14_DEPS_DIR
$(error M14_DEPS_DIR is not set (see scripts/build_android.sh))
endif

include $(CLEAR_VARS)
LOCAL_MODULE := curl_prebuilt
LOCAL_SRC_FILES := $(M14_DEPS_DIR)/$(TARGET_ARCH_ABI)/libcurl.a
include $(PREBUILT_STATIC_LIBRARY)

include $(CLEAR_VARS)
LOCAL_MODULE := m14jni
LOCAL_SRC_FILES := jni_bridge.cpp \
  $(NATIVE)/core/src/timeline.cpp $(NATIVE)/core/src/psi.cpp $(NATIVE)/core/src/controller.cpp \
  $(NATIVE)/core/src/metadata.cpp $(NATIVE)/core/src/repository.cpp $(NATIVE)/core/src/receiver.cpp \
  $(NATIVE)/core/src/pts.cpp $(NATIVE)/core/src/psi_worker.cpp \
  $(NATIVE)/platform/gst_playback.cpp $(NATIVE)/platform/http_get.cpp $(NATIVE)/platform/curl_client.cpp \
  $(NATIVE)/platform/sqlite_cache.cpp $(NATIVE)/platform/session_runtime.cpp \
  $(TP)/sqlite/sqlite3.c
LOCAL_C_INCLUDES := $(LOCAL_PATH)/$(NATIVE)/core/include $(LOCAL_PATH)/$(NATIVE)/platform $(LOCAL_PATH)/$(TP) \
  $(LOCAL_PATH)/$(TP)/sqlite $(LOCAL_PATH)/$(TP)/curl/include
LOCAL_CPPFLAGS := -std=c++17 -fexceptions
LOCAL_CFLAGS := -DSQLITE_THREADSAFE=1 -DCURL_STATICLIB
LOCAL_LDLIBS := -llog -landroid
LOCAL_STATIC_LIBRARIES := curl_prebuilt
LOCAL_SHARED_LIBRARIES := gstreamer_android
include $(BUILD_SHARED_LIBRARY)

ifndef GSTREAMER_ROOT_ANDROID
$(error GSTREAMER_ROOT_ANDROID is not set)
endif
GSTREAMER_ROOT := $(GSTREAMER_ROOT_ANDROID)/$(TARGET_ARCH_ABI)
GSTREAMER_NDK_BUILD_PATH := $(GSTREAMER_ROOT)/share/gst-android/ndk-build/
include $(GSTREAMER_NDK_BUILD_PATH)/plugins.mk
GSTREAMER_PLUGINS := coreelements app audioconvert audioresample videoconvertscale typefindfunctions volume \
  rtsp rtp rtpmanager udp playback mpegtsdemux videoparsersbad audioparsers androidmedia opengl opensles autodetect libav
GSTREAMER_EXTRA_DEPS := gstreamer-app-1.0 gstreamer-video-1.0
include $(GSTREAMER_NDK_BUILD_PATH)/gstreamer-1.0.mk
