#!/usr/bin/env bash
# Launcher (TR-12): writes ONE run config (instance + epoch + verified assets) and starts both production processes.
# Usage: scripts/run_head_end.sh [MEDIA_DIR]   (default: media; needs prepare_media.py output)
set -euo pipefail
cd "$(dirname "$0")/.."
MEDIA="${1:-media}"
RUN="${M14_RUN_DIR:-run}"
python3 scripts/make_run_config.py --media "$MEDIA" --out "$RUN/broadcast.run.json" >/dev/null
build/streaming/m14_streamd --config "$RUN/broadcast.run.json" --rtsp-port "${M14_RTSP_PORT:-8556}" --http-port "${M14_STREAM_HTTP_PORT:-8081}" &
S=$!
trap 'kill "$S" "${M:-}" 2>/dev/null || true; wait || true' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
CLOCK="http://127.0.0.1:${M14_STREAM_HTTP_PORT:-8081}/v1/clock"
for i in $(seq 1 150); do
  curl -sf "$CLOCK" >/dev/null && break
  kill -0 "$S" 2>/dev/null || exit 1
  sleep 1
done
curl -sf "$CLOCK" >/dev/null || { echo "Streaming clock did not start." >&2; exit 1; }
PYTHONPATH=servers/metadata servers/metadata/.venv/bin/python -m m14meta.app --config "$RUN/broadcast.run.json" \
  --rtsp-base "${M14_RTSP_BASE:-rtsp://10.0.2.2:${M14_RTSP_PORT:-8556}}" --port "${M14_META_PORT:-8080}" --streaming-url http://127.0.0.1:${M14_STREAM_HTTP_PORT:-8081} &
M=$!
wait -n "$S" "$M"
