# SuDTV1_M14 — Broadband managed IPTV receiver (Rewind and Quality Selection)

Specification: `specification/` (start at `specification/handoff/00-START-HERE.md`).

## Build and test the portable C++ core (host)
```
cmake -S receiver/native -B build/native -DM14_SANITIZE=ON
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```
## Generate synthetic media (needs ffmpeg/ffprobe; output is git-ignored)
```
python3 media-tools/prepare_media.py --scale 0.1 --out media   # smoke run
python3 media-tools/prepare_media.py                            # full durations
build/native/psi_dump media/one-a_high.ts                       # own PAT/PMT parser
```
## Status
See `evidence/STATUS.md`. Nothing is claimed beyond what is recorded there.

---
# M14 — Broadband Managed IPTV Receiver

Project documentation and implementation repository. The specification is maintained under `specification/`.
