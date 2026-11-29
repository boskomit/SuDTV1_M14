#!/usr/bin/env bash
# M14 installation script (Ubuntu 22.04/24.04 or Debian-like). Builds everything from this checkout.
#
#   scripts/install.sh host      servers + C++ core + tests + demo media           (about 10 min, ~2 GB)
#   scripts/install.sh android   Android SDK/NDK/AVD, GStreamer Android SDK, APK   (about 40 min, ~15 GB, large downloads)
#   scripts/install.sh all       both
# Options: --yes (no questions)  --skip-apt (do not install system packages)  --full-media (full-length media instead of the short demo set)  --dry-run
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
MODE="${1:-host}"; shift || true
YES=0; SKIP_APT=0; SCALE=0.25; DRY=0
for a in "$@"; do case "$a" in --yes) YES=1;; --skip-apt) SKIP_APT=1;; --full-media) SCALE=1.0;; --dry-run) DRY=1;; *) echo "unknown option $a"; exit 2;; esac; done
run() { echo "+ $*"; [ "$DRY" = 1 ] || "$@"; }
say() { echo; echo "== $*"; }
confirm() { [ "$YES" = 1 ] && return 0; read -r -p "$1 [y/N] " r; [[ "$r" =~ ^[Yy] ]]; }

APT_PKGS="build-essential cmake ninja-build pkg-config git curl unzip xz-utils rsync python3 python3-venv python3-pip ffmpeg netcat-openbsd
 libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libgstrtspserver-1.0-dev
 gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly gstreamer1.0-libav gstreamer1.0-rtsp
 libavformat-dev libavcodec-dev libavutil-dev libswscale-dev"

install_apt() {
  [ "$SKIP_APT" = 1 ] && { echo "skipping system packages (--skip-apt)"; return; }
  command -v apt-get >/dev/null || { echo "apt-get not found: install these packages yourself: $APT_PKGS"; return; }
  local missing=""; for p in $APT_PKGS; do dpkg -s "$p" >/dev/null 2>&1 || missing="$missing $p"; done
  [ -z "$missing" ] && { echo "all system packages present"; return; }
  echo "missing system packages:$missing"
  local SUDO=""; [ "$(id -u)" != 0 ] && SUDO="sudo"
  confirm "install them with $SUDO apt-get?" && run $SUDO apt-get update && run $SUDO apt-get install -y $missing || { echo "run manually: sudo apt-get install -y$missing"; exit 1; }
}

host() {
  say "System packages"; install_apt
  say "Pinned third-party sources (libcurl, SQLite, nlohmann/json)"; run scripts/fetch_deps.sh
  say "C++ core, platform adapters and host tools"; run cmake -S receiver/native -B build/native; run cmake --build build/native -j"$(nproc)"
  say "Host unit tests"; run ctest --test-dir build/native --output-on-failure
  say "Streaming server"; run cmake -S servers/streaming -B build/streaming; run cmake --build build/streaming -j"$(nproc)"; run ctest --test-dir build/streaming --output-on-failure
  say "Metadata server (Python venv)"; run python3 -m venv servers/metadata/.venv; run servers/metadata/.venv/bin/pip -q install -r servers/metadata/requirements.txt
  [ "$DRY" = 1 ] || (cd servers/metadata && .venv/bin/python -m pytest -q tests)
  say "Demo media (scale $SCALE; synthetic H.264/AAC with burned-in timecode)"; run python3 media-tools/prepare_media.py --scale "$SCALE" --out media
  say "Run configuration + asset verification"; run python3 scripts/make_run_config.py --media media --out run/broadcast.run.json; run build/streaming/m14_streamd --config run/broadcast.run.json --verify-only
  echo; echo "HOST INSTALL OK. Start the head-end with: scripts/run_head_end.sh media   (see docs/UPUTSTVO.md)"
}

android() {
  local SDK="${ANDROID_HOME:-$HOME/Android/Sdk}"; export ANDROID_HOME="$SDK"
  say "Android SDK at $SDK (needs about 15 GB free)"; df -h "$HOME" | tail -1
  confirm "continue with the Android toolchain installation (large downloads)?" || exit 1
  if [ ! -x "$SDK/cmdline-tools/latest/bin/sdkmanager" ]; then
    run mkdir -p "$SDK/cmdline-tools"; run curl -sSLo /tmp/cmdline-tools.zip https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip
    run unzip -q -o /tmp/cmdline-tools.zip -d /tmp/cmdtools-unzip; run rm -rf "$SDK/cmdline-tools/latest"; run mv /tmp/cmdtools-unzip/cmdline-tools "$SDK/cmdline-tools/latest"
  fi
  local SM="$SDK/cmdline-tools/latest/bin/sdkmanager"
  # sdkmanager needs a JDK; the system one or the JDK 17 below
  if [ ! -d "$HOME/jdk17" ] || ! ls "$HOME"/jdk17/jdk-17* >/dev/null 2>&1; then
    say "JDK 17 (Temurin) into ~/jdk17"; run mkdir -p "$HOME/jdk17"; run curl -sSL -o /tmp/jdk17.tgz "https://api.adoptium.net/v3/binary/latest/17/ga/linux/x64/jdk/hotspot/normal/eclipse"; run tar xzf /tmp/jdk17.tgz -C "$HOME/jdk17"
  fi
  J17="$(ls -d "$HOME"/jdk17/jdk-17* 2>/dev/null | head -1)"; [ -n "$J17" ] && export JAVA_HOME="$J17" && export PATH="$J17/bin:$PATH"
  say "SDK packages"; [ "$DRY" = 1 ] || yes | "$SM" --licenses >/dev/null 2>&1 || true
  run "$SM" "platform-tools" "emulator" "platforms;android-34" "build-tools;34.0.0" "ndk;27.1.12297006" "cmake;3.22.1" "system-images;android-36;android-tv;x86"
  if ! "$SDK/emulator/emulator" -list-avds 2>/dev/null | grep -q '^Television_1080p$'; then
    say "AVD Television_1080p"; [ "$DRY" = 1 ] || echo no | "$SDK/cmdline-tools/latest/bin/avdmanager" create avd -n Television_1080p -k "system-images;android-36;android-tv;x86" -d tv_1080p
  fi
  local GST="${GSTREAMER_ROOT_ANDROID:-$HOME/Android/gstreamer-sdk}"
  if [ ! -d "$GST/x86/lib" ]; then
    say "GStreamer Android SDK 1.24.13 (x86 tree only, about 1.2 GB download)"; run mkdir -p "$GST"
    run curl -sSL -o "$GST/gst.tar.xz" https://gstreamer.freedesktop.org/data/pkg/android/1.24.13/gstreamer-1.0-android-universal-1.24.13.tar.xz
    run tar xf "$GST/gst.tar.xz" -C "$GST" x86; run rm -f "$GST/gst.tar.xz"
  fi
  say "Build and (if an emulator or device is connected) install the APK"; run scripts/build_android.sh
  echo; echo "ANDROID INSTALL OK. Start everything with: scripts/run_demo.sh   (see docs/UPUTSTVO.md)"
}

case "$MODE" in host) host;; android) android;; all) host; android;; *) sed -n 2,9p "$0"; exit 2;; esac
