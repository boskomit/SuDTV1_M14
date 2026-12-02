# Verification status (actual results only)

Per-test table: `evidence/results.csv` (statuses PASS / PARTIAL / NOT EXECUTED; nothing is claimed beyond the cited evidence).
Environment: `evidence/environment.md`. Compliance record: `docs/DEVIATIONS.md`. Run instructions: `docs/RUNBOOK.md`, `docs/ANDROID.md`.

## Summary
- Host unit/integration tests: 7 receiver ctest cases (ASan/UBSan), 1 streaming ctest case, 7 pytest cases: all pass; clean-checkout build verified (R01).
- Presented position vs an independent burned-in timecode (host): 0 ms error; rewind 0.26 s from the independent target (limit 2 s); quality switch 0.15 s (limit 2 s).
- Android TV emulator: latency 5 x 20 attempts all within limits (median ~0.72 s); 100-operation stress without orphan sessions; 30-minute continuity without stall.
- A/V synchronization (host, independent cues): 56 cue pairs, worst 19 ms (limit 150 ms).
- Fault injection (host): 8/8 checks; media loss recognised in 4.82 s.

## Not done / not verified (do not treat as passed)
- No packet capture (pcap): tcpdump needs root. Protocol evidence is an RTSP transcript and the TS captured after depayload.
- Audible volume/mute (FR-04.02/04.03) not verified: no audio capture path.
- TC-A02 (guide/service-list UI timing, stale display) not executed; TC-A01/A03/A05/A07 only partially (see results.csv).
- A/V skew, position accuracy and live lag were measured on the host runtime (where an independent oracle exists), not on the Android runtime.
- Corrupt-TS fault injection and provider rename/removal cases not executed.
- Emulator image is API 36 x86 (not the API 28 candidate); MediaCodec is not used for H.264/AAC on this image (software decoders verified in traces).
- Instructor confirmation of the metadata-server language (FastAPI vs C++) is still pending per the specification; the Python profile is the implemented one.
