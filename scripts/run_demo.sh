#!/usr/bin/env bash
# Starts the complete demonstration: head-end (streaming + REST), Android TV emulator, APK, UDP redirect, app.
# Usage: [M14_MEDIA=media-user] scripts/run_demo.sh [--ubuntu|--fedora] [--no-emulator]      Stop with Ctrl+C (the head-end is stopped; close the emulator window yourself).
set -euo pipefail
cd "$(dirname "$0")/.."
platform_request=
case "${1:-}" in --ubuntu|--fedora) platform_request="${1#--}"; shift;; esac
. scripts/platform/select.sh
select_platform "$platform_request"
export ANDROID_HOME="${ANDROID_HOME:-$HOME/Android/Sdk}"
ADB="$ANDROID_HOME/platform-tools/adb"
EMULATOR="$ANDROID_HOME/emulator/emulator"
APK="${M14_BUILD_DIR:-$HOME/.m14-build}/receiver/android/app/build/outputs/apk/debug/app-debug.apk"
MEDIA="${M14_MEDIA:-media}"
RUN="${M14_RUN_DIR:-run}"
META_PORT="${M14_META_PORT:-8080}"
CLOCK_URL="http://127.0.0.1:$META_PORT/v1/clock"
if [ ! -x build/streaming/m14_streamd ] || [ ! -x servers/metadata/.venv/bin/python ]; then
  echo "Run scripts/install.sh host first." >&2
  exit 1
fi
if [ "${1:-}" != "--no-emulator" ]; then
  if [ ! -x "$ADB" ] || [ ! -x "$EMULATOR" ] || [ ! -f "$APK" ]; then
    echo "Run scripts/install.sh android first." >&2
    exit 1
  fi
  if ! "$ADB" devices | grep -q 'emulator-.*device'; then
    "$EMULATOR" -accel-check || { echo "Android Emulator requires access to KVM. See docs/ANDROID.md." >&2; exit 1; }
  fi
fi
mkdir -p "$RUN"
if curl --silent --max-time 2 "$CLOCK_URL" >/dev/null; then
  echo "A server is already listening on port $META_PORT. Stop the previous demo before switching media." >&2
  exit 1
fi
# keep the machine awake: a host suspend breaks the playback timeline and the emulator (observed during verification)
inhibit=()
if command -v systemd-inhibit >/dev/null && systemd-inhibit --what=sleep:idle true 2>/dev/null; then
  inhibit=(systemd-inhibit --what=sleep:idle --who=m14-demo --why=demonstration)
fi
echo "== head-end (REST :$META_PORT) using $MEDIA — log: $RUN/headend.log"
scripts/run_head_end.sh "$MEDIA" > "$RUN/headend.log" 2>&1 &
HE=$!
trap 'kill "$HE" 2>/dev/null || true; wait "$HE" 2>/dev/null || true' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
for i in $(seq 1 180); do
  kill -0 "$HE" 2>/dev/null || break
  curl -sf "$CLOCK_URL" >/dev/null && break
  sleep 1
done
if ! kill -0 "$HE" 2>/dev/null || ! curl -sf "$CLOCK_URL" >/dev/null; then
  echo "Head-end did not start. See $RUN/headend.log." >&2
  exit 1
fi
echo "head-end is up (the live position starts at 0 now; rewind needs history: wait 40 s before the first 30 s rewind)"
if [ "${1:-}" != "--no-emulator" ]; then
  if ! "$ADB" devices | grep -q 'emulator-.*device'; then
    echo "== starting emulator Television_1080p (first boot takes about a minute)"
    avd_home="${ANDROID_AVD_HOME:-${ANDROID_EMULATOR_HOME:-${ANDROID_USER_HOME:-$HOME/.android}}/avd}"
    avd_dir=$(sed -n 's/^path=//p' "$avd_home/Television_1080p.ini")
    avd_config="$avd_dir/config.ini"
    if ! grep -q '^hw.keyboard *= *yes$' "$avd_config"; then
      sed -i '/^hw\.keyboard[[:space:]]*=/d' "$avd_config"
      printf '\nhw.keyboard = yes\n' >> "$avd_config"
    fi
    key_forwarding=()
    if "$EMULATOR" -help-use-keycode-forwarding 2>&1 | grep -q -- '  -use-keycode-forwarding'; then
      key_forwarding=(-use-keycode-forwarding)
    fi
    nohup "${inhibit[@]}" env "${platform_emulator_env[@]}" \
      "$EMULATOR" -avd Television_1080p -no-snapshot -gpu "${M14_EMULATOR_GPU:-$platform_gpu}" \
      "${key_forwarding[@]}" > "$RUN/emulator.log" 2>&1 &
    emu_pid=$!
    for i in $(seq 1 120); do
      [ "$("$ADB" -e shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break
      kill -0 "$emu_pid" 2>/dev/null || break
      sleep 2
    done
    [ "$("$ADB" -e shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] || { echo "emulator did not boot, see $RUN/emulator.log" >&2; exit 1; }
  fi
  "$ADB" -e install -r "$APK"
  redirects=$("$ADB" -e emu redir list)
  for port in 5000 5001; do
    if ! grep -q "udp:$port[[:space:]]*=>[[:space:]]*$port" <<< "$redirects"; then
      "$ADB" -e emu redir add "udp:$port:$port"
    fi
  done
  "$ADB" -e shell am start -n rs.m14.iptv/.LiveActivity >/dev/null
  echo "== app started. Keyboard: Up/Down channel, digits+Enter, Backspace rewind, Q quality, Space Go Live, G guide, L list, I info, M mute, Left/Right volume"
fi
wait $HE
