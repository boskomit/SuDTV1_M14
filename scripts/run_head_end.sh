#!/usr/bin/env bash
# Launch both production processes with one shared epoch/instance (TR-12).
# Usage: scripts/run_head_end.sh [MEDIA_DIR]   (default: media; needs prepare_media.py output)
set -euo pipefail
cd "$(dirname "$0")/.."
MEDIA="${1:-media}"
CFG="$MEDIA/broadcast.json"
INSTANCE="inst-$(date +%s)"
EPOCH_MS="$(( $(date +%s) * 1000 ))"
build/streaming/m14_streamd --config "$CFG" --media "$MEDIA" --instance "$INSTANCE" --epoch-utc-ms "$EPOCH_MS" &
S=$!
trap 'kill $S 2>/dev/null' EXIT
sleep 1
PYTHONPATH=servers/metadata servers/metadata/.venv/bin/python -m m14meta.app --config "$CFG" --rtsp-base "${M14_RTSP_BASE:-rtsp://10.0.2.2:8556}" --port 8080 --clock-url http://127.0.0.1:8081/v1/clock
