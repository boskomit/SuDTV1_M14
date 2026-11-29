#!/usr/bin/env bash
# Launcher (TR-12): writes ONE run config (instance + epoch + verified assets) and starts both production processes.
# Usage: scripts/run_head_end.sh [MEDIA_DIR]   (default: media; needs prepare_media.py output)
set -euo pipefail
cd "$(dirname "$0")/.."
MEDIA="${1:-media}"
RUN="${M14_RUN_DIR:-run}"
python3 scripts/make_run_config.py --media "$MEDIA" --out "$RUN/broadcast.run.json" >/dev/null
build/streaming/m14_streamd --config "$RUN/broadcast.run.json" &
S=$!
trap 'kill $S 2>/dev/null' EXIT
for i in $(seq 1 50); do curl -sf localhost:8081/v1/clock >/dev/null 2>&1 && break; sleep 0.2; done
PYTHONPATH=servers/metadata servers/metadata/.venv/bin/python -m m14meta.app --config "$RUN/broadcast.run.json" \
  --rtsp-base "${M14_RTSP_BASE:-rtsp://10.0.2.2:8556}" --port 8080 --streaming-url http://127.0.0.1:8081
