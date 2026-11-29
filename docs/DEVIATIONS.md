# Compliance record: what differs from the specification and what the environment forced

Rule followed: implementation 1:1 with the approved TR/design. Earlier deviations introduced by the implementer (Kotlin metadata
cache, hand-written HTTP client, decodebin-only pipeline, in-Kotlin clock sampling, Kotlin volume model, 4 s digit timeout, stale
request ids, config split between processes, etc.) were removed; see git history. What remains is environmental or a documented
engineering decision inside the delegated space.

| # | Item | Status | Reason / evidence |
|---|---|---|---|
| 1 | TR-02 runtime image: API 36 x86 (32-bit) TV AVD instead of the API 28 x86_64 *candidate* | Allowed by TR-02 ("select an available TIF-capable image by the feasibility gate, not by API number alone") | The only Android TV image offered by sdkmanager here. Fingerprint in `evidence/environment.md` |
| 2 | TR-24 "prefer MediaCodec, software fallback if verified" | Fallback in effect, verified | `first_frame ... decoders=decodebin,avdec_aac,decodebin,avdec_h264` trace on the emulator: decodebin does not select an `amcviddec` element on this image; MediaCodec AAC fails Codec2 configuration ("failed config"), so AAC is software (`mediaCodecAudio=false`) |
| 3 | Design candidate RTSP port 8554 | 8556 | The Android emulator's gRPC endpoint occupies host port 8554. All ports are configuration |
| 4 | TR-20 RTP over UDP into the emulator | Unchanged transport, needs a UDP redirect | `adb emu redir add udp:5000:5000` / `5001` (receiver uses a fixed client port pair); documented in `docs/ANDROID.md` |
| 5 | Build path | ndk-build (required by the GStreamer Android SDK) cannot handle spaces in paths | `scripts/build_android.sh` mirrors sources to `~/.m14-build` |
| 6 | Dependency hashes | Trust-on-first-use (curl); json.hpp and SQLite hashes matched the values recalled; PGP signatures not verified | `scripts/fetch_deps.sh` |
| 7 | JDK | JDK 17 (Temurin tarball in `~/jdk17`) used by `build_android.sh` | TR-02 |
| 8 | Screenshots of the picture | `adb screencap` cannot capture TvView's secure surface; picture confirmed visually by the user; HUD/dialogs are captured | independent position evidence comes from the burned-in timecode on the host path |
| 9 | Anchor access | Receiver reads anchors through the REST process' read-only projection (`GET /v1/playback-anchors/{id}`), which proxies the streaming process | TR-21 allows either |
| 10 | NFR-14/NFR-18 etc. on Android | Measured on the host runtime where an independent oracle exists; Android runs record latency/stability only | see `evidence/STATUS.md` |
