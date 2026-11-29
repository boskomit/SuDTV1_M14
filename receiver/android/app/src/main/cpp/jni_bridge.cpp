#include <jni.h>
#include <android/log.h>
#include "m14/psi.hpp"
#define TAG "m14jni"
extern "C" JNIEXPORT jstring JNICALL Java_rs_m14_iptv_NativeBridge_coreSelfTest(JNIEnv* env, jclass) {
  // Smoke check that the portable core is linked: CRC of the empty-PAT-like vector.
  const unsigned char v[] = {0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00};
  unsigned crc = m14::mpegCrc32(v, sizeof v);
  char b[64]; snprintf(b, sizeof b, "core ok crc=%08x", crc);
  __android_log_print(ANDROID_LOG_INFO, TAG, "%s", b);
  return env->NewStringUTF(b);
}
