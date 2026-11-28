# Open Questions

## Functional review — closed

OQ-01–OQ-07 and OQ-09–OQ-42 are resolved at functional level. Historical discussion and resolutions are preserved in the Decision Log and Git history. OQ-06 is superseded by OQ-54 (project-owned TIF application).

- OQ-22: EPG coverage preceding and following 24 hours; title, start and end times; selected service only.
- OQ-36: Reconcile valid complete catalogue including removals; manual refresh optional.
- OQ-37: Latest valid selection retained during channel rate limit; execute at expiry.
- OQ-38: EPG refresh every 6 hours; startup and service selection when missing/stale.
- OQ-39: Complete keyboard mapping approved; Space only in normal viewing.
- OQ-40: High/Low, High default, Low fallback.
- OQ-41: All simulated history since server startup; no pre-start or future content as history.
- OQ-42: Hybrid RTSP + server-side media seeking selected after instructor consultation. Parse PAT/PMT for each newly activated stream; continuous table-version monitoring not mandatory for stable SPTS; reacquire on relevant structure changes. Track presented playback position independently.

## Deferred (not FR blockers)

- OQ-08: Resolved by OQ-54; verify actual TIF runtime, not system-app customization.
- TR/design: RTSP version and compatible client/server libraries, MP2T support and access to received TS for project parser, seekable live behavior, global timeline mapping, PCR/PTS and random-access point handling, RTP/session transitions, exact media preparation and verification. Hybrid approach is approved but no implementation or PoC is verified.

## NFR review — closed

OQ-43–OQ-52 approved on 2026-11-28. OQ-45 selects option B for live quality switching (preserve live mode/current live edge); rewind mode preserves the historical position within ±2 s. The remaining proposed numerical thresholds and reference conditions are approved as written. OQ-52 evaluates EPG coverage at successful retrieval time; valid cached data need not maintain a continuously rolling +24 h horizon. See Decision Log and approved NFR baseline. Technical feasibility remains to be verified.

## TR review — approved
- OQ-53: New RTSP presentation per operation approved.
- OQ-54: Project-owned TIF-integrated Live TV application from outset; OQ-08 closed.
- OQ-55: Python/FastAPI primary; C++17 alternative under identical REST contract. Instructor confirmation of metadata-server language is pending; only one profile is required.
- OQ-56: Kotlin and Android Views/XML approved.
- Feasibility gates: Android TV image and TIF, GStreamer ABI/plugins and MP2T, actual render timestamp observation, server remux/anchor and cross-programme continuity. All NOT EXECUTED.

## Final package status
Design/test authored under team delegation; no further design review requested. OQ-55 instructor confirmation remains pending (Python primary/C++ alternative). All implementation feasibility gates and test execution remain NOT EXECUTED. No mandatory requirement waived.
