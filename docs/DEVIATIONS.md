# Documented deviations and findings (actual, not hidden)

| # | Baseline says | What was done | Why / status |
|---|---|---|---|
| 1 | TR-15: libcurl + SQLite native metadata adapter | Metadata HTTP client, validation and last-valid-snapshot file cache are in Kotlin (`Metadata.kt`); freshness policy 24 h / 6 h, 5 s deadline, atomic replace | Time. The portable core still owns arbitration/timeline/PSI. Needs team approval or a later move into C++ (`IMetadataClient`/`ICache` ports not yet implemented) |
| 2 | TR-02: JDK 17, API 28 x86_64 AVD | JDK 21, API 36 x86 (32-bit) TV AVD | Only TV image offered by sdkmanager; recorded in evidence |
| 3 | Design: RTSP 8554 | RTSP on 8556 | Emulator gRPC occupies host 8554 |
| 4 | TR-24: parser branch own worker | PSI parsing runs on the leaky queue's streaming thread (bounded 2 MiB, leaky=downstream) | Equivalent isolation from playback; no separate worker thread |
| 5 | TR-28: actual render timestamp | Clock-scheduled callback at the sink pad's running time | Not a render-sink instrument; must be validated against visible timecode (NOT VERIFIABLE until then) |
| 6 | TR-21 anchor via REST host | Anchor served by the streaming process on loopback :8081 and read directly by the receiver (emulator reaches it through 10.0.2.2) | A LAN device would need the metadata process to proxy it |
| 7 | TR-20 RTP/UDP | Emulator NAT blocks host->guest UDP unless forwarded; fixed client ports 5000/5001 + emulator console `redir add udp:5000:5000`, `udp:5001:5001` | Transport is unchanged (UDP unicast) |
