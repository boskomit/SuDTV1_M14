# Test Specification — v0.6.0

Status: planned, all cases NOT EXECUTED. Baseline 0.4.0 and Design 0.5.0. No build or playback claim. Test stages Gate, Unit, Integration, Acceptance and Review. Gate failures block dependent implementation. Use one receiver, controlled local network, two services, aligned High/Low SPTS, recorded runtime and exact source checksums. Latency attempts count all eligible nonsuperseded operations (including failures); 18/20 meets target, no discard/retry. For each latency metric run its own 20 attempts; quality covers both modes. Timing uses independent visible content markers and external clock, not the implementation's unverified estimate. State actual results separately; statuses PASS, FAIL, NOT EXECUTED, NOT VERIFIABLE. Document excluded superseded/invalid commands and reasons. Do not claim success from compilation or request acknowledgement. Fixture paths, tools and commands are finalized at feasibility gate.

## TC-G01 — TIF and runtime

**Level:** Gate  
**Traceability:** FR-11.01–11.09 NFR-30 TR-02–08 TR-35

**Preconditions / input:** Clean candidate Android TV image, APK, both servers, permitted non-root app.

**Procedure:** Record fingerprint/ABI/features; install; discover input; publish channel/program; tune via TvView; replace surface; exercise custom controls.

**Expected:** Registration, provider access and actual surface playback succeed; no bypass player or privileged edits.

**Evidence:** ADB/logcat, manifest, screen video, packet capture.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-G02 — MP2T and rendered timing

**Level:** Gate  
**Traceability:** FR-09.04–09.05 FR-10.03 FR-11.05 FR-11.07 NFR-09–14 NFR-28 TR-20–24 TR-28–29 TR-35

**Preconditions / input:** One SPTS asset with visible time markers, both quality variants.

**Procedure:** Capture DESCRIBE/SETUP/PLAY, UDP RTP and depayloaded TS; correlate anchor, PTS and rendered frame; compare actual frame time independently.

**Expected:** PT33 MP2T, actual sound/video and inspectable TS; rendered timeline independently corroborated; failures block implementation gate.

**Evidence:** SDP/pcap, TS capture, timecode video, anchor and sink logs.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-G03 — Boundary remux and server seek

**Level:** Gate  
**Traceability:** FR-09.03–09.11 NFR-09–15 NFR-21 TR-12–13 TR-17–23 TR-35

**Preconditions / input:** Two programme assets with aligned profiles and distinct markers.

**Procedure:** Seek just before programme and cycle boundaries in both variants; observe continuous session, decode and compare positions; terminate.

**Expected:** Correct occurrence/quality, no future media, continuous timestamps, actual playback and clean termination.

**Evidence:** Index/hashes, pcap, ffprobe, A/V evidence.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-U01 — Timeline and availability

**Level:** Unit  
**Traceability:** FR-05.03 FR-05.08 FR-05.11 FR-07.01 FR-09.03 FR-09.10–09.11 TR-13 TR-30

**Preconditions / input:** Fake monotonic clock, playlist durations 120/180/60 s, epoch 0.

**Procedure:** Assert t=0,119999999us,120s,300s,360s,515s; test target before 0, earliest position, overflow and future target.

**Expected:** Correct half-open interval, cycle and offset (515s: cycle index 1, B at 35s); clamp only if earlier playable; future rejected.

**Evidence:** CTest output and independent expected vector.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-U02 — Seek index

**Level:** Unit  
**Traceability:** FR-05.04 FR-06.03 FR-09.05 FR-09.07 TR-17–19

**Preconditions / input:** Sorted verified index at 0,1,2,3s; asset checksum.

**Procedure:** Query 0,2.9,3s; corrupt hash, missing index, unsorted entries; compare independently decoded IDRs.

**Expected:** Previous valid point 0,2,3s; invalid assets rejected, no unverified byte seek.

**Evidence:** Index fixture and CTest results.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-U03 — PAT and PMT

**Level:** Unit  
**Traceability:** FR-10.01–10.05 NFR-22–23 TR-26–27

**Preconditions / input:** Independently constructed PSI fixtures with known programme, PCR and ES PIDs/types.

**Procedure:** Feed complete, fragmented, multiple sections, nonzero pointer, programme 0, multiple PAT mappings, adaptation and continuity; compare to golden fields.

**Expected:** Complete current valid tables match exact expected fields; programme 0 not PMT mapping.

**Evidence:** Golden binary fixtures, external inspection and CTest results.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-U04 — Malformed transport

**Level:** Unit  
**Traceability:** FR-10.04 NFR-22 TR-25–27

**Preconditions / input:** Fixtures from U03 plus intentionally damaged copies.

**Procedure:** Inject CRC error, TEI, invalid length, truncation, duplicate, missing continuity and discontinuity; then valid repetition.

**Expected:** No false valid result; safe reset; valid repeat recovers, no crash.

**Evidence:** CTest logs; sanitizer report when available.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-U05 — Command arbitration

**Level:** Unit  
**Traceability:** FR-02.01–02.04 FR-02.07 FR-02.09 FR-05.10 FR-06.02 FR-08.04 FR-08.06 NFR-03 TR-31

**Preconditions / input:** Fake clock/player, ordered catalogue 1,2,3.

**Procedure:** Check wrap and invalid direct number; submit 2 at 0ms, 3 at 150ms, 1 at 400ms; advance to 500ms; inject old completion; pending rewind and Go Live.

**Expected:** Only last desired selection activates at expiry; >=500ms initiation gap; old completion ignored; pending rules obeyed.

**Evidence:** Deterministic event log and CTest.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-U06 — Timeout and recovery state

**Level:** Unit  
**Traceability:** FR-06.06 FR-08.01–08.03 FR-08.06–08.07 NFR-16–18 TR-29–33

**Preconditions / input:** Fake clock and playback adapter.

**Procedure:** Accept without render; advance 10s; inject stale render; fail recovery at 10s; inject media loss at 5s; release during pending.

**Expected:** Terminal failure by deadlines; one restore at most; no stale success; Released terminal.

**Evidence:** State transition assertions.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-U07 — Metadata cache policy

**Level:** Unit  
**Traceability:** FR-01.01–01.05 FR-03.01–03.04 FR-08.05 NFR-26–27 TR-11 TR-14–16

**Preconditions / input:** Fake cache, clock and HTTP snapshots.

**Procedure:** Boot; repeat identical catalogue; valid removal, incomplete response; advance 24h/6h; select stale EPG; simulate failed fetch and restart.

**Expected:** Stable IDs, valid complete removal only; stale cache retained; deadlines and refresh triggers correct.

**Evidence:** CTest plus DB inspection.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-U08 — PSI queue and generation

**Level:** Unit  
**Traceability:** FR-10.03–10.05 NFR-20 NFR-23 TR-25 TR-27 TR-33

**Preconditions / input:** Bounded queue with slow consumer and two generations.

**Procedure:** Force overflow; switch generation; push valid repeated tables; cancel worker.

**Expected:** Queue bounded; partial reset; no old-generation evidence; worker exits.

**Evidence:** Queue counters and test logs.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-I01 — REST contract and clock

**Level:** Integration  
**Traceability:** FR-01.01–01.02 FR-03.01–03.03 FR-09.01–09.03 FR-09.06 FR-09.10 NFR-08 NFR-27 NFR-33 TR-12–16 TR-21 TR-23

**Preconditions / input:** Selected metadata profile, two services, known epoch and schedule.

**Procedure:** GET catalogue, EPG, clock; validate OpenAPI and cross-record invariants; unknown ID; stop streaming authority; compare schedule to independent prefix arithmetic.

**Expected:** 200 correct schema/coverage, 404 unknown, 503 unavailable; clock instance matches streaming; no language-dependent receiver behavior.

**Evidence:** HTTP fixtures, schema validator, oracle comparison.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-I02 — TV Provider projection

**Level:** Integration  
**Traceability:** FR-01.02–01.05 FR-03.04 FR-11.01–11.03 NFR-26 NFR-30 TR-06 TR-11 TR-15

**Preconditions / input:** Valid snapshots, installed TIF input, existing unrelated input if available.

**Procedure:** Publish twice; modify name and remove one valid service; refresh EPG; feed invalid snapshot.

**Expected:** Stable channel URIs, no duplicates, correct programmes, no unrelated row changes; invalid data retains valid rows.

**Evidence:** Provider queries and ADB logs.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-I03 — RTSP lifecycle and wire format

**Level:** Integration  
**Traceability:** FR-09.04–09.09 NFR-19 NFR-28 TR-19–24

**Preconditions / input:** Servers and RTP capture, two qualities.

**Procedure:** Start live URI; historical URI; unknown service/quality, future target and stale instance; TEARDOWN and disconnect.

**Expected:** Standard RTSP control; MPEG-TS PT33; correct selected content, invalid rejected; obsolete send ceases <=2s on explicit termination; disconnect cleanup observed.

**Evidence:** pcap, server session counters and timestamps.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-I04 — Anchor and actual presentation

**Level:** Integration  
**Traceability:** FR-05.03–05.04 FR-06.03–06.04 FR-07.01 FR-11.07 NFR-09–13 TR-21 TR-28–30

**Preconditions / input:** Visible timecode, synchronized independent capture, anchor endpoint.

**Procedure:** Compare emitted video PTS to anchor; render after seek, then at later sample; inject stale/missing anchor; test PTS wrap fixture.

**Expected:** Valid mapping, actual position independently verified; no successful state on invalid anchor or pre-render event.

**Evidence:** Capture, decoded frame markers, logs.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-I05 — Received PSI verification

**Level:** Integration  
**Traceability:** FR-10.01–10.05 NFR-22–23 TR-24–27 TR-34

**Preconditions / input:** Captured received TS in each quality and operation.

**Procedure:** Compare own parser results to external inspection after zap, rewind, quality and Go Live; force malformed/missing tables.

**Expected:** All fields exact; result <=2s after complete tables; no false success, correct request identity.

**Evidence:** TS bytes, TSDuck/ffprobe output, parser JSON.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-I06 — JNI / surface / audio

**Level:** Integration  
**Traceability:** FR-04.02–04.04 FR-11.04–11.08 NFR-14 NFR-20 TR-07–10 TR-29 TR-33

**Preconditions / input:** APK with active session and test tone.

**Procedure:** Tune, change gain/mute; replace/null/restore surface; release while callback pending; recreate session.

**Expected:** No success without surface; audible gain/mute correct; no stale callback or retained session; settings persist across playback operations.

**Evidence:** Logcat, audio/video recording, resource counts.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A01 — Startup and zapper

**Level:** Acceptance  
**Traceability:** US-01 HLR-01 HLR-02 FR-01.01–01.05 FR-02.01–02.09 FR-08.04 FR-11.09 NFR-02–03 NFR-24

**Preconditions / input:** Fresh receiver, at least two services; known channel order.

**Procedure:** Boot; first channel; Up/Down wrap; numeric Enter; list select; invalid number; rapid input; observe info/manual close.

**Expected:** All methods actual selected live service; first available startup; invalid no action; latest valid wins; info 3±0.5s; 18/20 eligible changes <=3s, gap >=500ms.

**Evidence:** Screen video, command/render timestamps, sample table.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A02 — Guide and metadata UI

**Level:** Acceptance  
**Traceability:** US-02 HLR-03 FR-03.01–03.04 FR-08.05 NFR-07–08 NFR-26–27

**Preconditions / input:** Valid cache and known selected schedule.

**Procedure:** Open G; compare title/time and service; change channel; empty schedule; disconnect REST; retry; advance test clock.

**Expected:** Selected-only schedule; cached controls <=1s in 10 openings each; metadata terminal <=5s; coverage ±24h at fetch, cache policy correct.

**Evidence:** Screen, HTTP logs, schedule oracle, timing.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A03 — Keyboard and audio

**Level:** Acceptance  
**Traceability:** US-03 HLR-04 FR-04.01–04.05 NFR-01

**Preconditions / input:** Active service and keyboard only.

**Procedure:** Exercise every approved normal/dialog key, numeric buffer, Esc, volume, M, change stream and quality.

**Expected:** No mouse; controls match mapping; 20 visible valid actions <=250ms; volume/mute persist; no double gain.

**Evidence:** Screen video and timing/audio evidence.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A04 — Rewind selection and repeat

**Level:** Acceptance  
**Traceability:** US-04 HLR-05 FR-05.01–05.10 NFR-04 NFR-09

**Preconditions / input:** Stable live, history >90s, identifiable timeline.

**Procedure:** Backspace, adjust left/right, cancel; reopen default 30; confirm 90; repeat while delayed; attempt second pending confirmation.

**Expected:** Playback continues while selecting; cancel no seek; each target from actual presented confirmation; error <=2s; pending blocked; >=18/20 <=5s.

**Evidence:** Independent frame times, logs and sample sheet.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A05 — Historical boundary

**Level:** Acceptance  
**Traceability:** FR-05.08 FR-05.11 FR-08.02 NFR-09 NFR-25 TR-30

**Preconditions / input:** Start near earliest available position.

**Procedure:** Request rewind before history; then while at earliest; repeat with no prior content.

**Expected:** Clamp to earliest playable if earlier exists, otherwise no operation; brief nonblocking notice 2±0.5s; no false success.

**Evidence:** Frame/time evidence and screen capture.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A06 — Quality switching

**Level:** Acceptance  
**Traceability:** US-05 HLR-06 FR-06.01–06.06 FR-09.06–09.07 NFR-05 NFR-10 NFR-13 NFR-15

**Preconditions / input:** Aligned high/low content; stable live and historical playback.

**Procedure:** Switch High/Low in both modes; select same; inject switch failure; compare independent content events.

**Expected:** Live remains LIVE/current edge; historical first frame within ±2s of captured position; 18/20 <=5s across modes; same no-op; failure retains/restores when feasible; alignment <=100ms.

**Evidence:** Resolution evidence, markers and samples.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A07 — Delay and Go Live

**Level:** Acceptance  
**Traceability:** US-06 HLR-07 FR-07.01–07.03 NFR-06 NFR-11–13

**Preconditions / input:** Stable rewound playback with known timeline.

**Procedure:** Observe delay for 30s, repeat after quality/rewind; press Space; sample stable live after 5s settling for 30s.

**Expected:** Delay error <=2s, refresh/resolution 1s; Go Live same service/quality, LIVE within 1s of render; 18/20 <=5s; live lag 0–5s.

**Evidence:** Independent clock/frame markers and timestamped screen capture.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A08 — Failure and recovery

**Level:** Acceptance  
**Traceability:** US-07 HLR-08 FR-06.06 FR-08.01–08.07 NFR-08 NFR-16–19

**Preconditions / input:** Fault injection controls and previous stable playback.

**Procedure:** Drop metadata, reject rewind, stop RTP, corrupt TS, supersede pending operations; retry/Go Live/zap.

**Expected:** Actionable errors, 10s operation deadline, loss <=5s, recovery <=10s; no stale success; prior playback restored if feasible or unavailable with recovery.

**Evidence:** Fault timeline, logs and screen recording.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A09 — Stability and resource release

**Level:** Acceptance  
**Traceability:** FR-09.09 FR-11.08 NFR-19–20 TR-33

**Preconditions / input:** Reference runtime and session counters.

**Procedure:** Perform 100 mixed zap/rewind/quality/live and superseding commands; release; inspect sender and owned resources.

**Expected:** No crash/deadlock/orphan session, explicit stop <=2s, no active session-owned resources after cleanup.

**Evidence:** Operation log, resource counters, pcap.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-A10 — Continuous playlist and A/V

**Level:** Acceptance  
**Traceability:** FR-09.10–09.11 FR-11.05 NFR-14–15 NFR-21

**Preconditions / input:** Playlist cycle <30min, independent A/V sync markers.

**Procedure:** Play 30min crossing programme and cycle boundaries; inspect 10 sync cues across modes and qualities; compare source variant markers.

**Expected:** No unexpected termination or unplanned stall >3s; absolute A/V skew <=150ms; variant alignment <=100ms.

**Evidence:** Recording, independent timing analysis, asset hashes.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

## TC-R01 — Architecture and build reproducibility

**Level:** Review  
**Traceability:** HLR-09 HLR-10 HLR-11 NFR-29–33 TR-01–04 TR-14 TR-34–35

**Preconditions / input:** Clean checkout, documented tool manifest, selected metadata profile.

**Procedure:** Review dependencies and C++ core host build; follow installation/launch instructions; change compatible server endpoint; inspect evidence traceability.

**Expected:** Core independent of Android/GStreamer headers; no UI parser changes for compatible endpoint; clean build and launch; documented versions, evidence and failures.

**Evidence:** Build logs, dependency report, configuration diff, trace matrix.

**Actual result:** Not recorded.  
**Status:** NOT EXECUTED.

