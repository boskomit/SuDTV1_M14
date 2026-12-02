# Technical Requirements — Approved Baseline 0.4.0

**Baseline approved:** 28 November 2026. **Editorial revision:** 2 December 2026.

The technical requirements define the architecture, selected technologies and interfaces of the M14 managed IPTV receiver and its supporting head-end. They refine the approved functional and non-functional requirements without changing their scope or acceptance criteria.

## Architecture and technology profile

The design follows the layered architecture, platform glue, producer–consumer model and TV Input Framework described in Lectures 5–7. Lecture 4 provides the basis for separating media delivery (RTP), playback control (RTSP) and metadata delivery (REST). Lecture 3 establishes the MPEG-TS, PAT/PMT and media timing concepts.

| Area | Selected technology |
|---|---|
| Receiver application | Kotlin, Android Views/XML, Android TV TIF |
| Portable DTV middleware | C++17, connected to Android through JNI |
| Media processing | GStreamer |
| Streaming head-end | C++17, GStreamer RTSP server, libavformat |
| Media preparation | FFmpeg / ffprobe |
| Distribution | RTSP 1.0 over TCP; MPEG-TS over RTP/RTCP UDP unicast |
| Metadata server | Python/FastAPI; conditional C++17 alternative |
| Native metadata and storage | libcurl, nlohmann/json, SQLite |
| Build and verification | CMake/CTest, Android Gradle/NDK |

The server provides live and historical content from a common broadcast timeline. A playback transition opens a new RTSP presentation for the selected service, quality and position. Seeking is performed on the server using verified random-access points. REST provides metadata and read-only timing information, not playback control. PTS and the random-access index support position mapping; PCR supports transport timing validation.

The selected technologies are project engineering decisions, rather than technologies prescribed by the lectures. Project-owned C++ middleware, Android TV/TIF and RTSP with server-side seeking are mandatory. The original, approved implementation contracts and feasibility conditions are preserved by the same TR identifiers in [Technical Baseline Reference](technical-baseline-reference.md). They remain normative; this document provides the readable architectural view. No verification result is claimed.

## Environment and architecture

### TR-01 — Native middleware

**Requirement Traceability:** FR-01.01–01.05, FR-02.05–02.09, FR-05.01–05.11, FR-06.01–06.06, FR-07.01–07.03, FR-08.01–08.07, FR-10.01–10.05; NFR-29

**Requirement Statement**

The portable C++17 middleware owns service and metadata policy, playback control, timeline management and PAT/PMT parsing. Kotlin handles the UI and Android/TIF integration only; Python is confined to server-side metadata and preparation tools. The same native core supports host tests and Android.

**Acceptance Criteria**

A host build exercises the core without Android, JNI or GStreamer headers; Android links the same core into its JNI library.

### TR-02 — Reference development and runtime

**Requirement Traceability:** FR-11.01–11.09; NFR-30,31

**Requirement Statement**

Use Ubuntu 24.04 LTS for reference development and a verified TIF-capable Android TV runtime. API 28 x86_64 is the initial candidate, not a fixed requirement. Document exact toolchain, dependencies, ABI and network configuration; verify UDP reachability.

**Acceptance Criteria**

Record actual image fingerprint, feature declarations, packages, ABI, network route, tool versions and successful launch; an ordinary phone image is not acceptable.

### TR-03 — Layer contracts and platform glue

**Requirement Traceability:** FR-09.04–09.05, FR-10.01–10.05, FR-11.04–11.08; NFR-28,29,33

**Requirement Statement**

Separate the Live TV application, DTV middleware, middleware-defined platform glue, platform/PAL/OS and HAL/drivers. Platform-independent interfaces isolate the portable core from Android and GStreamer types. TIF is the service integration boundary, not the decoder. No custom HAL or broadcast tuner SDK is required.

**Acceptance Criteria**

Dependency review and host tests demonstrate platform independence; media, metadata and C&C interfaces remain distinct.

### TR-04 — Build and repository organization

**Requirement Traceability:** FR-09.01–09.11, FR-11.09; NFR-31,32

**Requirement Statement**

Separate receiver, server, media preparation, configuration, test and specification assets in the repository. Pin dependencies and provide reproducible native, Android and server builds, together with licensed synthetic-media generation and hashes. Keep generated assets, binaries, secrets and machine-specific paths out of Git.

**Acceptance Criteria**

Clean checkout builds host tests, server and APK using documented commands; exact dependencies and launch order are recorded.

### TR-05 — Feasibility gate and UI selection

**Requirement Traceability:** FR-04.05, FR-11.01–11.09; NFR-28,30,31

**Requirement Statement**

Verify feasibility of the project-owned Kotlin Live TV application through TIF: input registration, channel publication, MPEG-TS/RTP playback, native video surface, timing observability, keyboard controls, selected-service EPG and M14 operations. Do not bypass TIF or substitute HLS or elementary-stream RTP for the required media delivery.

**Acceptance Criteria**

Save ADB/logcat, packet capture and frame/time evidence. If no candidate satisfies the gate, report blocker and seek decision; do not mark requirements fulfilled.

## Receiver application and TIF

### TR-06 — TIF registration and setup

**Requirement Traceability:** FR-11.01, FR-11.02, FR-11.09; NFR-30

**Requirement Statement**

Register the IPTV input as a TvInputService with the required binding permission, input metadata and setup activity. Verify discovery, channel visibility and TV Provider access using ordinary application permissions.

**Acceptance Criteria**

Installed APK exposes its own input; setup and channel publication succeed under actual non-root application permissions.

### TR-07 — Session and surface lifecycle

**Requirement Traceability:** FR-11.04–11.08; NFR-19,20,30

**Requirement Statement**

The TIF session manages tuning, video surfaces, framework volume and release. Tuning submits an asynchronous native command; success follows actual presentation. Surface removal stops presentation and cancels pending success. Release invalidates obsolete work and stops delivery; reattachment restores the active mode where feasible.

**Acceptance Criteria**

Tune, surface replacement/null and release are exercised; notifyVideoAvailable only after verified rendering, notifyVideoUnavailable on tune/loss; no callback after release.

### TR-08 — JNI ownership and event delivery

**Requirement Traceability:** FR-08.01, FR-08.06, FR-11.04–11.08; NFR-16,20,29

**Requirement Statement**

JNI connects the Kotlin application/TIF adapter with native playback through validated handles and explicit ownership. Commands flow toward the native runtime; immutable events and state snapshots return to the application thread. Release cancels or drains outstanding work without indefinitely blocking the UI.

**Acceptance Criteria**

Repeated creation/release and stale callback tests show no invalid handles, leaked references, or UI-thread network waits.

### TR-09 — Viewer commands and UI model

**Requirement Traceability:** FR-01.03, FR-02.01–02.06, FR-03.02–03.03, FR-04.01–04.05, FR-05.01–05.10, FR-06.01–06.04, FR-07.02–07.03, FR-08.02–08.04; NFR-01,07,24,25

**Requirement Statement**

The Kotlin UI implements the approved keyboard controls and dialogs. Channel selection uses TIF tuning; other playback controls use scoped TIF commands. Rewind requires confirmation. The interface displays native playback state, with 3 s information dialogs, 2 s boundary notices and actionable errors. No independent player is permitted.

**Acceptance Criteria**

All approved keys and dialog contexts work without mouse; selection alone never seeks; actual quality and LIVE/delay indicators match core state.

### TR-10 — Audio settings

**Requirement Traceability:** FR-04.02–04.04, FR-11.06; NFR-14

**Requirement Statement**

The native receiver owns volume and mute settings across playback transitions. Apply application and framework gain only once in the audio pipeline before presentation. Muting produces zero gain.

**Acceptance Criteria**

Volume/mute survive zap, rewind, quality and Go Live; no duplicate gain multiplication and audible output follows controls.

### TR-11 — TV Provider synchronization

**Requirement Traceability:** FR-01.02–01.05, FR-03.01–03.04, FR-11.02–11.03; NFR-26,27,30

**Requirement Statement**

Project validated service and EPG metadata into Android TV Provider using stable service and programme identities. Preserve channel URIs, reconcile complete snapshots using UTC schedule times and remove obsolete records only after validation. Update only records owned by the IPTV input.

**Acceptance Criteria**

Repeated synchronization creates no duplicates; channel URI remains stable across metadata updates; provider matches native cache and selected-service EPG.

## Metadata and simulated head-end

### TR-12 — Shared broadcast clock and configuration

**Requirement Traceability:** FR-03.03, FR-09.01–09.03, FR-09.06–09.07, FR-09.10–09.11; NFR-15,27,33

**Requirement Statement**

The independent streaming and metadata servers share one validated broadcast configuration, epoch, instance identity and programme schedule. The streaming server maintains a monotonic broadcast clock; metadata uses the same timeline for UTC schedules. Restart creates a new instance and invalidates old timing mappings.

**Acceptance Criteria**

Servers agree on timeline, occurrence IDs and schedule; receiver rejects stale instance anchors after restart.

### TR-13 — Global timeline mapping

**Requirement Traceability:** FR-05.03, FR-05.08, FR-07.01, FR-09.03, FR-09.10–09.11; NFR-09–13

**Requirement Statement**

Represent content position in microseconds since broadcast start. Map the continuous timeline to each service's repeating programmes and asset offsets without resetting at cycle boundaries. Only already-broadcast content is available for rewind; clamp to the earliest playable position only if earlier content exists. Programme identities distinguish cycles.

**Acceptance Criteria**

Boundary, large-time, repeated-cycle, clamp and restart unit tests produce deterministic positions; no duplicated physical media per cycle.

### TR-14 — REST contract

**Requirement Traceability:** FR-01.01–01.05, FR-03.01–03.04, FR-08.05, FR-09.01–09.02, FR-09.06; NFR-08,26,27,28,33

**Requirement Statement**

Expose versioned HTTP/JSON service catalogue, EPG and read-only clock interfaces. EPG covers the preceding and following 24 h at retrieval, without implying pre-start playback availability. The primary Python/FastAPI and conditional C++17 alternatives share the same OpenAPI contract, validation and error semantics; only one is required. REST does not control playback.

**Acceptance Criteria**

Independent requests verify schema, stable IDs, UTC time, selected-service coverage and error behavior.

### TR-15 — Native metadata client and cache

**Requirement Traceability:** FR-01.01–01.05, FR-03.01–03.04, FR-08.05; NFR-07,08,26,27

**Requirement Statement**

The native HTTP/JSON client validates metadata before atomic SQLite cache updates. Retrieve the catalogue and selected-service EPG at startup; refresh them every 24 h and 6 h, respectively, and retrieve missing or stale EPG on selection. Enforce a 5 s deadline, retain valid data on failure and cancel obsolete requests. TV Provider is a projection of the cache.

**Acceptance Criteria**

Offline startup, invalid JSON, complete-list removal, stale cache and controlled clock tests verify policies without duplicate rows.

### TR-16 — Clock correlation

**Requirement Traceability:** FR-07.01–07.02, FR-09.03; NFR-11–13

**Requirement Statement**

Correlate the server live clock with the receiver's monotonic clock using periodic read-only requests, initially every 10 s. Reject stale-instance or high-latency samples (initially above 500 ms RTT), track uncertainty and report unavailable timing when the mapping is invalid. This is distinct from PCR recovery.

**Acceptance Criteria**

Compare derived live position with independent server timeline; validate under reference network and clock changes; tune interval only within approved NFRs.

## Media preparation and RTSP head-end

### TR-17 — Prepared media profiles

**Requirement Traceability:** FR-09.04–09.07, FR-09.10–09.11, FR-10.01–10.05; NFR-09,10,14,15,21,22

**Requirement Statement**

Prepare at least two cyclic services, with aligned High and Low H.264/AAC MPEG-TS variants at 25 fps. Initial profiles: High 1280×720 (~2.5 Mbps), Low 640×360 (~0.8 Mbps); stereo AAC-LC at 48 kHz. Use 1 s closed GOP/IDR spacing, consistent SPTS identifiers and visible/audio timing cues. Store one TS per programme/quality.

**Acceptance Criteria**

Verify codec, GOP spacing, actual durations, PAT/PMT and cross-variant alignment before serving; reject mismatched assets.

### TR-18 — Random access index

**Requirement Traceability:** FR-05.04, FR-06.03, FR-09.05, FR-09.07; NFR-09,10,15

**Requirement Statement**

Prepare a random-access index for each asset and quality, recording verified seek locations, normalized PTS, duration and asset hash. Select the latest valid random-access point at or before the target while retaining decoder/table context. PCR supports validation, but is not the sole seek reference.

**Acceptance Criteria**

Index points verified against decoded frames; binary search gives bounded backward error with prepared 1 s GOP; index invalidated on asset hash change.

### TR-19 — Server source and remux

**Requirement Traceability:** FR-09.04–09.05, FR-09.10–09.11; NFR-09,10,14,21,28

**Requirement Statement**

The C++ streaming service performs indexed source seeking and GStreamer remultiplexing without runtime re-encoding. Preserve continuous PTS/DTS and relative A/V timing across programme and cycle boundaries; repeat PAT/PMT/PCR. Deliver clock-paced MPEG-TS over RTP using bounded buffers, never ahead of the live edge.

**Acceptance Criteria**

Packet capture proves MP2T; decoded sequence crosses boundaries without timestamp reset, A/V drift or unexpected EOS; inspect PAT/PMT and decoder entry.

### TR-20 — RTSP profile and session start seeking

**Requirement Traceability:** FR-05.04, FR-06.02–06.03, FR-07.03, FR-09.04–09.09; NFR-02,04–06,09,10,19,28

**Requirement Statement**

Use RTSP 1.0/TCP control and RTP/RTCP UDP unicast (MP2T/90000, payload 33). Each playback transition creates a new non-shared RTSP resource identifying service, quality and live/historical target. The server validates and seeks on session start; the previous delivery is torn down. Arbitrary global in-session Range seeking is not required. REST is not playback control.

**Acceptance Criteria**

Packet trace shows RTSP session lifecycle and server-side seek on each confirmed rewind; historical and live deliveries use actual RTP MP2T. Invalid targets or unavailable resources never silently select unrelated content.

### TR-21 — Start anchor metadata

**Requirement Traceability:** FR-05.03–05.04, FR-06.03, FR-07.01, FR-09.05; NFR-09–13

**Requirement Statement**

Expose read-only start-anchor metadata for each playback request, mapping the requested/effective and actual broadcast positions to the emitted video PTS. Make anchors available within the operation deadline and expire them on cleanup. Verify the mapping against remultiplexed TS; RTP timestamps alone do not identify video presentation position.

**Acceptance Criteria**

Anchor corresponds to independently inspected emitted TS and correct generation; no successful presentation position is reported without valid mapping.

### TR-22 — Server lifecycle and failure

**Requirement Traceability:** FR-08.06–08.07, FR-09.08–09.09; NFR-16–20

**Requirement Statement**

Each RTSP delivery owns its source, transport and cancellation state. Maintain one active delivery per viewer in steady state. Explicit teardown or supersession releases resources within 2 s; disconnect cleanup is bounded (initial 10 s idle timeout). Reject invalid service, quality, position or instance using protocol errors.

**Acceptance Criteria**

Repeated switching and teardown show no orphan sender; injected failures reach terminal state. Verify actual library timeout/cleanup behavior.

### TR-23 — Media and metadata evidence separation

**Requirement Traceability:** FR-09.01–09.11, FR-10.03; NFR-28,32

**Requirement Statement**

Maintain separate streaming and metadata endpoints. Correlate requested and served media through request identities, asset/timeline information and delivery events. Retain packet captures and media hashes. Clock and anchor metadata must not replace RTP delivery or RTSP control.

**Acceptance Criteria**

Network trace distinguishes REST JSON, RTSP control and RTP MPEG-TS; logs correlate requested and served media.

## Native playback, timing and parser

### TR-24 — RTP reception and native pipeline

**Requirement Traceability:** FR-09.04–09.05, FR-10.01–10.05, FR-11.05–11.07; NFR-02,04–06,14,28,30

**Requirement Statement**

GStreamer receives RTP/UDP and extracts MPEG-TS, initially with 150 ms jitter latency. Split the TS into independent PAT/PMT parsing and A/V playback branches. Demultiplex, decode and present synchronized audio and video through the audio output and TIF surface. Prefer MediaCodec; verified software decoding is acceptable.

**Acceptance Criteria**

Actual Android runtime displays and audibly plays both variants, captures raw TS after depay, and preserves A/V sync; check required elements at startup.

### TR-25 — Producer-consumer and bounded buffers

**Requirement Traceability:** FR-08.01, FR-10.01–10.04, FR-11.08; NFR-18,20,21,23,29

**Requirement Statement**

Use separate bounded parser and playback queues under the producer–consumer model (initially 2 MiB and 500 ms respectively). Parsing must not block reception or silently drop playback media. Parser overflow resets incomplete sections and records discontinuity. Cancel and drain workers safely before releasing resources.

**Acceptance Criteria**

Stress and malformed input do not deadlock; parser backlog is bounded, playback stays independent; no stale buffer crosses generation.

### TR-26 — Project-owned PSI section assembly

**Requirement Traceability:** FR-10.01–10.05; NFR-22,23

**Requirement Statement**

Implement portable C++ TS/PSI parsing independently of the playback library. Validate 188-byte packet framing, continuity, section boundaries, CRC and table completeness. PAT identifies programme-to-PMT mappings (excluding programme zero); PMT identifies PCR PID, elementary stream PIDs and types. Publish only complete valid current tables.

**Acceptance Criteria**

Unit fixtures cover split/multiple sections, pointer, CRC, loss, duplicates, invalid lengths, version and multiple PAT entries; compare received TS results with independent tool.

### TR-27 — Parser result lifecycle

**Requirement Traceability:** FR-10.03–10.05; NFR-22,23,32

**Requirement Statement**

Reset parser state on a new playback generation or relevant structure change. Publish and retain immutable validated PAT/PMT results associated with the correct service, quality and request. Invalid or incomplete tables must not be reported as valid. Stable prepared SPTS does not require continuous version monitoring.

**Acceptance Criteria**

Results observable within 2 s of complete required tables, attributable to correct stream; playback library parsing is independently separate.

### TR-28 — Presented position measurement

**Requirement Traceability:** FR-05.03, FR-06.03, FR-07.01–07.02; NFR-09–13

**Requirement Statement**

Map actual rendered video timestamps to the shared broadcast timeline using the server start anchor, PTS and pipeline clock mapping. Reset the mapping for each generation and handle timestamp wrap. Independently verify presentation timing against visible timecode; PCR, RTP arrival, upstream probes or position queries alone are insufficient.

**Acceptance Criteria**

Independently measure actual first frame and current presented position against timecode; demonstrate ±2 s targets and correct reference at confirmation. Gate on feasibility.

### TR-29 — Playback start and completion

**Requirement Traceability:** FR-06.04, FR-08.01, FR-11.07; NFR-02,04–06,16

**Requirement Statement**

Report playback success only after actual presentation of the expected generation on a valid surface with a verified anchor. RTSP acceptance and decoded buffers are intermediate events. Update the active service, mode and quality together, notify TIF and publish UI state. Failures terminate with typed errors.

**Acceptance Criteria**

Trace demonstrates command acceptance precedes actual presentation; stale render cannot complete a newer request.

### TR-30 — Rewind and quality control algorithm

**Requirement Traceability:** FR-05.01–05.11, FR-06.01–06.06, FR-07.03; NFR-04–06,09,10,13

**Requirement Statement**

Confirmed rewind subtracts selected 30 s steps from the presented position, preserves quality and clamps only when earlier content exists. A quality change retains live mode or the captured historical position; selecting the same quality is a no-op. Go Live preserves quality. Transitions use new RTSP presentations and retain the previous stable state for recovery.

**Acceptance Criteria**

Repeated rewind uses fresh rendered reference; both quality modes and Go Live conform to FR and NFR; no local recording or implicit return to live.

### TR-31 — State machine and arbitration

**Requirement Traceability:** FR-02.07–02.09, FR-05.10, FR-08.01–08.07; NFR-01–06,16,17,20

**Requirement Statement**

One native control executor manages playback state, deadlines and operation generations. Latest valid zap wins, with a 500 ms minimum initiation interval. Go Live supersedes rewind/quality, not pending zap. Block further rewind/quality confirmations during transitions, cancel obsolete work and ignore stale events. Use monotonic timers.

**Acceptance Criteria**

Deterministic host tests cover races, priority, rate-limit expiry, timeout and release; no obsolete completion changes current state.

### TR-32 — Error detection and recovery

**Requirement Traceability:** FR-08.01–08.07, FR-06.06; NFR-08,16–19

**Requirement Statement**

Distinguish RTSP, network, media, TS/anchor and decoder/surface failures from expected cancellation. Bound playback operations to 10 s including rate-limit delays, media-loss detection to 5 s and recovery to 10 s. Attempt one restoration of the previous stable mode, quality and historical position where feasible; otherwise report unavailable with applicable recovery controls. No unbounded retries.

**Acceptance Criteria**

Fault injection demonstrates terminal states and actionable messages; no false success, stale events or blocked controls.

### TR-33 — Resource ownership and shutdown

**Requirement Traceability:** FR-09.09, FR-11.08; NFR-19,20,29

**Requirement Statement**

Use RAII and explicit ownership for native sessions, buffers, library handles, threads, surfaces and JNI references. A single pipeline owner serializes transitions. Cancel producers, flush queues, detach callbacks, stop playback and release resources in order without blocking the UI. Record active resource counts.

**Acceptance Criteria**

100-operation stability and final release show no orphan active delivery or leaked session-owned resources.

## Verification and implementation gates

### TR-34 — Independent test instrumentation

**Requirement Traceability:** FR-10.03, FR-11.07; NFR-01–28,32

**Requirement Statement**

Record correlated command, RTSP response, actual rendering, parser, error and cleanup timestamps. Verify using independent timeline markers, synchronized audio cues and packet/metadata inspection. Preserve test IDs, environment, media hashes, logs and actual outcomes; never count an unexecuted test as passed.

**Acceptance Criteria**

Evidence supports approved 20-attempt metrics, accuracy, 100-operation stability and 30-minute continuity; detailed cases remain Test Specification.

### TR-35 — Implementation compatibility gates

**Requirement Traceability:** FR-09.04–09.05, FR-11.01–11.09; NFR-09–15,28–32

**Requirement Statement**

Verify native media/TIF compatibility and observable rendering first, then RTSP seeking, anchor mapping, timeline continuity and quality switching, followed by metadata and UI integration. Document feasibility issues and obtain approval before changing approved behavior. Preserve mandatory C++ middleware, TIF and RTSP/RTP MPEG-TS architecture; no ordinary player, HLS or non-TIF substitute.

**Acceptance Criteria**

Record each spike as NOT EXECUTED until real evidence; no production compatibility or NFR achievement is claimed by specification.

## External technical references (consulted, not execution evidence)
- Android TIF: https://developer.android.com/training/tv/tif/tvinput ; https://developer.android.com/reference/android/media/tv/TvInputService ; https://developer.android.com/reference/android/media/tv/TvView
- GStreamer RTSP and RTP: https://gstreamer.freedesktop.org/documentation/rtsp/rtspsrc.html ; https://gstreamer.freedesktop.org/documentation/rtp/rtpmp2tdepay.html ; https://gstreamer.freedesktop.org/documentation/rtp/rtpmp2tpay.html ; https://gstreamer.freedesktop.org/documentation/gst-rtsp-server/rtsp-media.html
- GStreamer Android surface: https://gstreamer.freedesktop.org/documentation/tutorials/android/video.html ; https://gstreamer.freedesktop.org/documentation/application-development/advanced/pipeline-manipulation.html
- Media3 RTSP supported sample formats: https://developer.android.com/media/media3/exoplayer/rtsp
- RFC 2326, RFC 2250, RFC 3550; course all-lectures(1).pdf Lectures 3–7.

## Approved decisions and conditional implementation profile

- **OQ-53 — RTSP:** New presentation per operation; no mandatory in-session global NPT Range.
- **OQ-54 / OQ-08 — Application:** Project-owned TIF-integrated Live TV application, subject to runtime feasibility verification.
- **OQ-55 — Metadata server:** Python/FastAPI is the primary profile, with a conditional C++17 alternative pending instructor confirmation of language scope. Only one conforming implementation is required; language scope is subject to confirmation before implementation commitment.
- **OQ-56 — Receiver technologies:** Kotlin and Android Views/XML, with JNI and C++17 middleware.

All 35 baseline requirements remain in force. Changes to approved FR/NFR require a documented decision. This editorial revision does not claim verification results.
