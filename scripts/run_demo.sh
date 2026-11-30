#!/usr/bin/env bash
# Starts the complete demonstration: head-end (streaming + REST), Android TV emulator, APK, UDP redirect, app.
# Usage: [M14_MEDIA=media-user] scripts/run_demo.sh [--no-emulator]      Stop with Ctrl+C (the head-end is stopped; close the emulator window yourself).
set -euo pipefail
cd "$(dirname "$0")/.."
export ANDROID_HOME="${ANDROID_HOME:-$HOME/Android/Sdk}"
ADB="$ANDROID_HOME/platform-tools/adb"
[ -f run/broadcast.run.json ] || { echo "run scripts/install.sh host first"; exit 1; }
# keep the machine awake: a host suspend breaks the playback timeline and the emulator (observed during verification)
INHIBIT=""; command -v systemd-inhibit >/dev/null && INHIBIT="systemd-inhibit --what=sleep:idle --who=m14-demo --why=demonstration"
echo "== head-end (REST :8080, anchors/clock :8081 loopback, RTSP :8556) — log: run/headend.log"
$INHIBIT scripts/run_head_end.sh "${M14_MEDIA:-media}" > run/headend.log 2>&1 &
HE=$!; trap 'kill $HE 2>/dev/null' EXIT
for i in $(seq 1 60); do curl -sf localhost:8080/v1/clock >/dev/null 2>&1 && break; sleep 1; done
curl -sf localhost:8080/v1/clock >/dev/null || { echo "head-end did not start, see run/headend.log"; exit 1; }
echo "head-end is up (the live position starts at 0 now; rewind needs history: wait 40 s before the first 30 s rewind)"
if [ "${1:-}" != "--no-emulator" ]; then
  if ! "$ADB" devices | grep -q 'emulator-.*device'; then
    echo "== starting emulator Television_1080p (first boot takes about a minute)"
    nohup $INHIBIT "$ANDROID_HOME/emulator/emulator" -avd Television_1080p -no-snapshot -gpu swiftshader_indirect > run/emulator.log 2>&1 &
    "$ADB" wait-for-device; until [ "$("$ADB" shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ]; do sleep 2; done
  fi
  APK="$HOME/.m14-build/receiver/android/app/build/outputs/apk/debug/app-debug.apk"
  [ -f "$APK" ] || { echo "APK not found; run scripts/install.sh android"; exit 1; }
  "$ADB" install -r "$APK" | tail -1
  "$ADB" emu redir add udp:5000:5000 >/dev/null; "$ADB" emu redir add udp:5001:5001 >/dev/null   # RTP/RTCP towards the emulator
  "$ADB" shell am start -n rs.m14.iptv/.LiveActivity >/dev/null
  echo "== app started. Keyboard: Up/Down channel, digits+Enter, Backspace rewind, Q quality, Space Go Live, G guide, L list, I info, M mute, Left/Right volume"
fi
wait $HE
