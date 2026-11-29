# Verification status (actual, host-only)

Environment: Ubuntu 24.04, g++ 13.3, CMake 3.28, ASan+UBSan build, ffmpeg/ffprobe from apt.

| Test | Status | Actual |
|---|---|---|
| TC-U01 timeline | PASS (host) | `ctest` TC-U01_timeline; expected vectors written independently of the code |
| TC-U03/U04 PAT/PMT | PASS (host) | `ctest` TC-U03_U04_psi; bitwise CRC oracle differs from library's table CRC |
| TC-U05/U06 controller | PASS (host) | `ctest` TC-U05_U06_controller; fake clock and player |
| TC-I05 (partial) | NOT VERIFIABLE yet | `psi_dump` equals ffprobe on ffmpeg-generated files, but those are local files, not TS received over RTP |
| TC-U02, U07, U08, I01–I04, I06, G01–G03, A01–A10, R01 | NOT EXECUTED | |

Not yet built: RTSP/streaming server (needs GStreamer dev packages), metadata server,
Android app/JNI (needs NDK, cmdline-tools, GStreamer Android SDK). No feasibility gate has run.

## Update: servers
| TC-U02 asset index | PASS (host) | `ctest` in build/streaming |
| TC-I01 (metadata, python profile) | PARTIAL PASS (host) | pytest: OpenAPI schema validation, independent EPG oracle, 404/503. Not yet run against a live streaming authority end to end by a script |
| TC-G03/I03 | PARTIAL | see evidence/TC-G03-partial/result.md |

Note: RTSP port is 8556 (not the design's candidate 8554) because the Android emulator's gRPC endpoint occupies host port 8554. Ports are configurable.
