# SuDTV1_M14 — Broadband managed IPTV receiver (Rewind and Quality Selection)

Specification: `specification/` (start at `specification/handoff/00-START-HERE.md`).

See the [M14 IPTV guide](docs/GUIDE.md) for setup, keyboard controls, and how the components work together.

## Run the Android TV demo on Fedora or Ubuntu

On Ubuntu 24.04:

```bash
scripts/install.sh --ubuntu all
scripts/run_demo.sh --ubuntu
```

On Fedora 45, follow the [RPM Fusion setup in the runbook](docs/RUNBOOK.md), then run:

```bash
scripts/install.sh --fedora all
scripts/run_demo.sh --fedora
```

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

For tests that read the on-screen timecode, generate a separate set with
`python3 media-tools/prepare_media.py --test-markers --out run/verification-media`.
## Status
See `evidence/STATUS.md`. Nothing is claimed beyond what is recorded there.

---
# M14 — Broadband Managed IPTV Receiver

Project documentation and implementation repository. The specification is maintained under `specification/`.
