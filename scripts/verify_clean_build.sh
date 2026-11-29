#!/usr/bin/env bash
# R01 / NFR-31: build everything from a clean checkout following the documented commands, run the host tests.
# Usage: scripts/verify_clean_build.sh [REPO_URL_OR_PATH] [BRANCH]   (needs: cmake, g++, python3, ffmpeg, GStreamer dev packages, Android SDK/NDK)
set -euo pipefail
SRC="${1:-$(cd "$(dirname "$0")/.." && pwd)}"; BR="${2:-}"
W="$(mktemp -d /tmp/m14-clean-XXXX)"; cd "$W"
git clone -q ${BR:+--branch "$BR"} "$SRC" repo && cd repo
echo "== checkout $(git rev-parse --short HEAD) in $W/repo"
scripts/fetch_deps.sh
cmake -S receiver/native -B build/native >/dev/null && cmake --build build/native -j"$(nproc)" >/dev/null
ctest --test-dir build/native --output-on-failure | tail -4
cmake -S servers/streaming -B build/streaming >/dev/null && cmake --build build/streaming -j"$(nproc)" >/dev/null
ctest --test-dir build/streaming --output-on-failure | tail -3
python3 -m venv servers/metadata/.venv && servers/metadata/.venv/bin/pip -q install -r servers/metadata/requirements.txt
(cd servers/metadata && .venv/bin/python -m pytest -q tests 2>&1 | tail -2)
python3 media-tools/prepare_media.py --scale 0.1 --out media | tail -1
python3 scripts/make_run_config.py --media media --out run/broadcast.run.json >/dev/null
build/streaming/m14_streamd --config run/broadcast.run.json --verify-only
M14_BUILD_DIR="$W/android-build" scripts/build_android.sh | tail -1
echo "CLEAN BUILD OK ($W)"
