# Implementation roadmap and gates

| Milestone | Work | Exit evidence |
|---|---|---|
| M0 | Confirm metadata language; pin host/SDK/NDK/GStreamer versions and candidate Android TV image; establish repository skeleton and CI host build | environment manifest; actual commands; decisions |
| M1 | Minimal Kotlin TvView/TvInputService, JNI library, Surface lifecycle, actual native render, UDP MP2T sample | TC-G01/G02; input registration, provider, independent render timestamp |
| M2 | Offline asset generation, index, shared config/epoch, RTSP nonshared resource factory and remux; historical seek and cyclic continuity | TC-G03, U01/U02, I03/I04; actual first frame and packet capture |
| M3 | Portable core state, fake adapters, PSI assembler and bounded queues | U03–U08; host CTest; exact parser fixtures and race tests |
| M4 | Selected metadata profile and contract, cache, TV Provider, catalogue/EPG refresh | I01/I02; OpenAPI validation and independent schedule oracle |
| M5 | Native GStreamer full integration, anchor mapping, render events, audio, recovery and JNI lifecycle | I04–I06; actual logs, parser evidence, independent timecode |
| M6 | Custom UI keyboard, dialogs, zapping, rewind, quality, LIVE, EPG and error actions | A01–A08; real TIF runtime |
| M7 | Stress, continuous playback, performance sample sets, independent review and demonstration | A09/A10/R01, all trace links and actual results |

M0/M1 feasibility work is intentionally before full implementation. M2 and M3 may proceed independently after their relevant prerequisites. Do not silently fall back to non-TIF or non-MP2T solutions. Record failures and seek approval before revising baseline. Do not wait for metadata language decision to perform independent receiver/streaming work.

## Planned build tree
receiver/android (Kotlin app, manifest, resources, Gradle wrapper); receiver/native/core (portable classes); receiver/native/platform (JNI, GStreamer, HTTP, SQLite); receiver/native/tests (host fixtures); servers/streaming (CMake); servers/metadata (selected profile); media-tools; config; tests; scripts. Keep reusable interfaces in core headers and platform-specific types outside them.

## Evidence directory convention
evidence/<test-id>/<run-id>/manifest.json, logs, capture, expected.json, actual.json and result.md. Include source commit, tool versions, runtime fingerprint, fixture SHA-256, timestamps, verdict and reason. Do not commit huge raw media/captures; publish controlled evidence separately and retain hashes.
