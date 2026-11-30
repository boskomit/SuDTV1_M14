#!/usr/bin/env bash
# Import YOUR OWN videos (any folder with .mp4/.mkv/.mov/... files) and prepare them as broadcast programmes.
# Usage: scripts/use_my_videos.sh ["../test streams"]      (default folder: "../test streams")
# Result: media-user/ (720p High + 360p Low, H.264/AAC in MPEG-TS, 1 s GOP, index, sha256, burned-in timecode),
#         run/broadcast.run.json verified by the streaming server.
# Then start the demo with:   M14_MEDIA=media-user scripts/run_demo.sh
# Optional lineup file DIR/lineup.json assigns files to services (see media-tools/prepare_media.py).
set -euo pipefail
cd "$(dirname "$0")/.."
SRC="${1:-../test streams}"
[ -d "$SRC" ] || { echo "folder not found: $SRC"; exit 1; }
[ -x build/streaming/m14_streamd ] || { echo "run scripts/install.sh host first"; exit 1; }
python3 media-tools/prepare_media.py --source "$SRC" --out media-user
python3 scripts/make_run_config.py --media media-user --out run/broadcast.run.json
build/streaming/m14_streamd --config run/broadcast.run.json --verify-only
echo; echo "READY. Start the demo with:  M14_MEDIA=media-user scripts/run_demo.sh"
