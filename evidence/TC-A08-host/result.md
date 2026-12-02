# TC-A08 fault injection (host runtime, real head-end processes, same SessionRuntime as Android)
`scripts/fault_tests.py`; raw results in faults.json. All 8 checks passed:
- F1a metadata server unreachable at boot -> terminal failure status immediately (limit 5 s, NFR-08); F1b retry afterwards retrieves the catalogue.
- F0 baseline live; F4 Go Live supersedes a pending rewind, final state live and no rewind success afterwards (FR-08.06).
- F2a complete media loss (streaming process killed) recognised 4.82 s after the last delivered media (limit 5 s, NFR-18); F2b ends in the unavailable state at once (limit 10 s, NFR-17).
- F3 Go Live recovers playback 0.24 s after the head-end returned (FR-08.03, NFR-06); F5 rewind beyond history clamps to the earliest position with notice BoundaryReached (FR-05.08).
NOT EXECUTED in this suite: corrupt transport stream injection and an RTSP-rejected rewind with a live head-end (typed RtspRejected is unit-tested in test_receiver). Timings use wall-clock arrival of host_cli lines (ms resolution).
