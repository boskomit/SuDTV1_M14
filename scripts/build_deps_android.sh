#!/usr/bin/env bash
# Build libcurl (static, http only) for one Android ABI with the NDK toolchain (TR-15). Output: $M14_DEPS_DIR/<abi>/libcurl.a
set -euo pipefail
ABI="${1:-x86}"
SRC="$(cd "$(dirname "$0")/.." && pwd)"
ANDROID_HOME="${ANDROID_HOME:-$HOME/Android/Sdk}"
NDK="$ANDROID_HOME/ndk/27.1.12297006"
OUT="${M14_DEPS_DIR:-$HOME/.m14-build/deps}/$ABI"
[ -f "$OUT/libcurl.a" ] && { echo "libcurl for $ABI already built"; exit 0; }
BLD="$OUT/cmake"
mkdir -p "$BLD"
cmake -S "$SRC/third_party/curl" -B "$BLD" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-28 \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DHTTP_ONLY=ON -DUSE_NGHTTP2=OFF \
  -DCURL_USE_OPENSSL=OFF -DCURL_ENABLE_SSL=OFF -DCURL_USE_LIBPSL=OFF -DUSE_LIBIDN2=OFF -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF \
  -DCURL_ZSTD=OFF -DCURL_USE_LIBSSH2=OFF -DCURL_DISABLE_LDAP=ON -DCMAKE_MAKE_PROGRAM="$ANDROID_HOME/cmake/3.22.1/bin/ninja" >/dev/null
cmake --build "$BLD" >/dev/null
cp "$BLD/lib/libcurl.a" "$OUT/libcurl.a"
echo "built $OUT/libcurl.a"
