#!/usr/bin/env bash
# ndk-build (required by the GStreamer Android SDK) cannot handle spaces in paths, so the sources are
# mirrored to a space-free build directory first. Usage: scripts/build_android.sh [install]
set -euo pipefail
SRC="$(cd "$(dirname "$0")/.." && pwd)"
B="${M14_BUILD_DIR:-$HOME/.m14-build}"
export ANDROID_HOME="${ANDROID_HOME:-$HOME/Android/Sdk}"
# TR-02: JDK 17 (Temurin tarball extracted to ~/jdk17; set M14_JAVA_HOME to override)
bundled_jdks=("$HOME"/jdk17/jdk-17*)
J17="${M14_JAVA_HOME:-${bundled_jdks[0]}}"
if [ -x "$J17/bin/java" ]; then
  export JAVA_HOME="$J17" PATH="$J17/bin:$PATH"
elif [ -n "${M14_JAVA_HOME:-}" ]; then
  echo "No JDK at $M14_JAVA_HOME." >&2
  exit 1
fi
java -version 2>&1 | head -1
export GSTREAMER_ROOT_ANDROID="${GSTREAMER_ROOT_ANDROID:-$HOME/Android/gstreamer-sdk}"
mkdir -p "$B"
export M14_DEPS_DIR="${M14_DEPS_DIR:-$B/deps}"
"$SRC/scripts/fetch_deps.sh" >/dev/null
"$SRC/scripts/build_deps_android.sh" x86
mkdir -p "$B/third_party/curl" "$B/third_party/sqlite" "$B/third_party/nlohmann"
rsync -a "$SRC/third_party/curl/include" "$B/third_party/curl/"
rsync -a "$SRC/third_party/sqlite/sqlite3.c" "$SRC/third_party/sqlite/sqlite3.h" "$B/third_party/sqlite/"
rsync -a "$SRC/third_party/nlohmann/json.hpp" "$B/third_party/nlohmann/"
rsync -a --delete --exclude build --exclude jniLibs --exclude obj --exclude gst-android-build --exclude .gradle --exclude .cxx --exclude local.properties "$SRC/receiver/" "$B/receiver/"
cd "$B/receiver/android/app/src/main"
NDK="$ANDROID_HOME/ndk/27.1.12297006"
"$NDK/ndk-build" -j8 NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=jni/Android.mk NDK_APPLICATION_MK=jni/Application.mk \
  NDK_LIBS_OUT=./jniLibs NDK_OUT=./obj GSTREAMER_ROOT_ANDROID="$GSTREAMER_ROOT_ANDROID" M14_DEPS_DIR="$M14_DEPS_DIR" | tail -5
cd "$B/receiver/android"
./gradlew -q assembleDebug
APK="$B/receiver/android/app/build/outputs/apk/debug/app-debug.apk"
echo "APK: $APK"
[ "${1:-}" = install ] && "$ANDROID_HOME/platform-tools/adb" install -r "$APK"
exit 0
