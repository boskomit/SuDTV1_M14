#!/usr/bin/env bash
# M14 installation script for Fedora Workstation and Ubuntu. Builds from this checkout.
#
#   scripts/install.sh host      servers + C++ core + tests + demo media           (about 10 min, ~2 GB)
#   scripts/install.sh android   Android SDK/NDK/AVD, GStreamer Android SDK, APK   (about 40 min, ~15 GB, large downloads)
#   scripts/install.sh all       both
# Prefix the mode with --ubuntu or --fedora to require that host profile.
# Options: --yes  --skip-system-packages  --full-media  --dry-run
set -euo pipefail
cd "$(dirname "$0")/.."
platform_request=
case "${1:-}" in --ubuntu|--fedora) platform_request="${1#--}"; shift;; esac
. scripts/platform/select.sh
select_platform "$platform_request"
MODE="${1:-host}"; shift || true
YES=0; SKIP_PACKAGES=0; SCALE=0.25; DRY=0
for a in "$@"; do case "$a" in --yes) YES=1;; --skip-system-packages|--skip-apt) SKIP_PACKAGES=1;; --full-media) SCALE=1.0;; --dry-run) DRY=1;; *) echo "unknown option $a"; exit 2;; esac; done
run() { printf '+'; printf ' %q' "$@"; printf '\n'; [ "$DRY" = 1 ] || "$@"; }
say() { echo; echo "== $*"; }
confirm() { [ "$YES" = 1 ] && return 0; read -r -p "$1 [y/N] " r; [[ "$r" =~ ^[Yy] ]]; }

install_packages() {
  if [ "$SKIP_PACKAGES" = 1 ]; then
    echo "skipping system packages"
    return
  fi
  local p
  local -a missing=()
  for p in "${platform_packages[@]}"; do
    platform_package_installed "$p" || missing+=("$p")
  done
  if [ "${#missing[@]}" = 0 ]; then
    echo "all system packages present"
    return
  fi
  echo "missing system packages: ${missing[*]}"
  if [ "$DRY" != 1 ]; then
    confirm "install them with $platform_package_manager?" || exit 1
  fi
  platform_install_packages "${missing[@]}"
}

host() {
  local python="${M14_PYTHON:-$platform_python}"
  say "System packages"; install_packages
  if [ "$DRY" != 1 ]; then
    if ! ffmpeg -hide_banner -encoders 2>/dev/null | awk '$2 == "libx264" { found=1 } END { exit !found }'; then
      echo "Media preparation requires FFmpeg with libx264. See docs/RUNBOOK.md." >&2
      exit 1
    fi
  fi
  say "Pinned third-party sources (libcurl, SQLite, nlohmann/json)"; run scripts/fetch_deps.sh
  say "C++ core, platform adapters and host tools"; run cmake -S receiver/native -B build/native; run cmake --build build/native -j"$(nproc)"
  say "Host unit tests"; run ctest --test-dir build/native --output-on-failure
  say "Streaming server"; run cmake -S servers/streaming -B build/streaming; run cmake --build build/streaming -j"$(nproc)"; run ctest --test-dir build/streaming --output-on-failure
  say "Metadata server (Python venv)"; run "$python" -m venv servers/metadata/.venv; run servers/metadata/.venv/bin/python -m pip -q install -r servers/metadata/requirements.txt
  [ "$DRY" = 1 ] || (cd servers/metadata && .venv/bin/python -m pytest -q tests)
  say "Demo media (scale $SCALE; synthetic H.264/AAC)"; run python3 media-tools/prepare_media.py --scale "$SCALE" --out media
  say "Run configuration + asset verification"; run python3 scripts/make_run_config.py --media media --out run/broadcast.run.json; run build/streaming/m14_streamd --config run/broadcast.run.json --verify-only
  [ "$DRY" = 1 ] || { echo; echo "HOST INSTALL OK. Start the head-end with: scripts/run_head_end.sh media   (see docs/UPUTSTVO.md)"; }
}

android() {
  local SDK="${ANDROID_HOME:-$HOME/Android/Sdk}"; export ANDROID_HOME="$SDK"
  say "Android SDK at $SDK (needs about 15 GB free)"; df -h "$HOME" | tail -1
  [ "$DRY" = 1 ] || confirm "continue with the Android toolchain installation (large downloads)?" || exit 1
  if [ ! -x "$SDK/cmdline-tools/latest/bin/sdkmanager" ]; then
    run mkdir -p "$SDK/cmdline-tools"; run curl -sSLo /tmp/cmdline-tools.zip https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip
    run unzip -q -o /tmp/cmdline-tools.zip -d /tmp/cmdtools-unzip; run rm -rf "$SDK/cmdline-tools/latest"; run mv /tmp/cmdtools-unzip/cmdline-tools "$SDK/cmdline-tools/latest"
  fi
  local SM="$SDK/cmdline-tools/latest/bin/sdkmanager"
  # sdkmanager needs a JDK; the system one or the JDK 17 below
  local jdk="${M14_JAVA_HOME:-}"
  local -a bundled_jdks=("$HOME"/jdk17/jdk-17*)
  if [ -z "$jdk" ] && [ ! -x "${bundled_jdks[0]}/bin/java" ]; then
    say "JDK 17 (Temurin) into ~/jdk17"; run mkdir -p "$HOME/jdk17"; run curl -sSL -o /tmp/jdk17.tgz "https://api.adoptium.net/v3/binary/latest/17/ga/linux/x64/jdk/hotspot/normal/eclipse"; run tar xzf /tmp/jdk17.tgz -C "$HOME/jdk17"
  fi
  bundled_jdks=("$HOME"/jdk17/jdk-17*)
  jdk="${jdk:-${bundled_jdks[0]}}"
  if [ "$DRY" != 1 ]; then
    export M14_JAVA_HOME="$jdk" JAVA_HOME="$jdk" PATH="$jdk/bin:$PATH"
  fi
  say "SDK packages"; [ "$DRY" = 1 ] || yes | "$SM" --licenses >/dev/null 2>&1 || true
  run "$SM" "platform-tools" "emulator" "platforms;android-34" "build-tools;34.0.0" "ndk;27.1.12297006" "cmake;3.22.1" "system-images;android-36;android-tv;x86"
  if [ "$DRY" = 1 ] || ! "$SDK/emulator/emulator" -list-avds 2>/dev/null | grep -q '^Television_1080p$'; then
    say "AVD Television_1080p"
    run "$SDK/cmdline-tools/latest/bin/avdmanager" create avd -n Television_1080p -k "system-images;android-36;android-tv;x86" -d tv_1080p <<< no
  fi
  local GST="${GSTREAMER_ROOT_ANDROID:-$HOME/Android/gstreamer-sdk}"
  if [ ! -d "$GST/x86/lib" ]; then
    say "Downloading GStreamer Android SDK 1.24.13 (about 1.2 GB, resumes a partial download)"
    run mkdir -p "$GST"
    run curl --fail --location --progress-bar --continue-at - --connect-timeout 30 \
      --speed-limit 1 --speed-time 90 --retry 2 \
      -o "$GST/gst.tar.xz" https://gstreamer.freedesktop.org/data/pkg/android/1.24.13/gstreamer-1.0-android-universal-1.24.13.tar.xz
    say "Extracting the x86 SDK from the archive"
    run tar xf "$GST/gst.tar.xz" -C "$GST" x86
    run rm -f "$GST/gst.tar.xz"
  fi
  say "Build the APK"; run scripts/build_android.sh
  [ "$DRY" = 1 ] || { echo; echo "ANDROID INSTALL OK. Start everything with: scripts/run_demo.sh   (see docs/UPUTSTVO.md)"; }
}

case "$MODE" in host) host;; android) android;; all) host; android;; *) sed -n 2,9p "$0"; exit 2;; esac
