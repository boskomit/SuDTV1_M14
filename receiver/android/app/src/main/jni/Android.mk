# ndk-build is used because the GStreamer Android SDK ships its integration as ndk-build makefiles.
# NOTE: make does not support spaces in paths; build through a space-free mirror (scripts/build_android.sh).
LOCAL_PATH := $(call my-dir)
NATIVE := ../../../../../native

include $(CLEAR_VARS)
LOCAL_MODULE := m14jni
LOCAL_SRC_FILES := jni_bridge.cpp \
  $(NATIVE)/core/src/timeline.cpp $(NATIVE)/core/src/psi.cpp $(NATIVE)/core/src/controller.cpp \
  $(NATIVE)/platform/gst_playback.cpp $(NATIVE)/platform/http_get.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)/$(NATIVE)/core/include $(LOCAL_PATH)/$(NATIVE)/platform
LOCAL_CPPFLAGS := -std=c++17 -DM14_WITH_GST
LOCAL_LDLIBS := -llog -landroid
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
