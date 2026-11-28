# START HERE — M14 implementation handoff v1.0.0

This archive contains the complete approved requirements and delegated design/test specification. The task is to implement, not redesign, M14. No implementation or feasibility test has yet been run. Read in this order: PROJECT_CONTEXT, requirements 01–05, design/01-design-specification, design/contracts, verification/01-test-specification and traceability.csv, this handoff, then implementation roadmap. PDF is the human-readable consolidated view; detailed modular requirements and acceptance criteria remain authoritative. If conflict is found, preserve team-approved FR/NFR and report it before changing behavior.

## Non-negotiables
- Android TV + TIF, own Kotlin Views/XML LiveActivity using TvView and registered TvInputService, provider channels/programmes. No separate player bypass.
- Native C++17 DTV middleware and own PAT/PMT parser on actually received TS, not library results. C++ streaming server. GStreamer selected subject to practical compatibility.
- Two independent production processes; metadata REST JSON, RTSP 1.0 control, MPEG-TS MP2T over RTP/RTCP UDP unicast. No HLS or separate elementary-stream RTP substitution.
- New RTSP resource/session on playback transitions; server-side PTS/random-access seeking, common broadcast timeline and cyclic schedule. Historical position from actual presented frame; live quality switch stays live. Never claim success at command acceptance.
- Two qualities, exact keyboard mapping, confirmed 30s increments, selected-service EPG, approved timeouts and numeric thresholds. Preserve requirement identifiers.
- Metadata implementation language is pending instructor confirmation: FastAPI primary, C++17 alternative under same OpenAPI and tests. Implement exactly one metadata profile once confirmed; other work can proceed first.
- No fabricated execution evidence. If a feasibility gate fails, record actual blocker and alternatives, escalate any change to approved constraints.

## Workflow
Create implementation branches from reviewed main. Small commits by milestone; never force-push shared history. Keep a requirements/test coverage ledger. Record environment fingerprint and tool versions, dependency licenses, commands, logs, captures and fixture hashes. Generated media and SDK/build files stay out of Git. Do not add large test binaries; use synthetic generation. No secrets in config.
Read the independent test oracle before implementation. Use fake clock and fake playback/HTTP adapters for host unit tests. For each operation add generation-tagged logs and monotonic timestamps at command, actual render, error, parser completion and release. Use test results template, distinguish PASS/FAIL/NOT EXECUTED/NOT VERIFIABLE. All baseline tests presently NOT EXECUTED.

## Definition of done
Clean checkout builds native tests, both server processes and APK with documented prerequisites. All mandatory use cases work on a verified Android TV runtime through TIF. Wire capture proves RTSP and MP2T RTP; own parser independently verified. Rewind and quality position measured with independent content markers; complete 20-attempt latency sets, 100-operation resource test and 30-minute continuity test. Record actual results against all applicable FR/NFR/TR and evidence. No baseline threshold is silently weakened. Final demonstration documented and repeatable. If any test remains blocked, clearly report it rather than mark complete.
