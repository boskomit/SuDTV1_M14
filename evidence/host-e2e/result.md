# Host end-to-end (SessionRuntime = Receiver + libcurl + SQLite + GStreamer, fake sinks) against the real head-end
Command: `build/native/host_player 127.0.0.1` with `scripts/run_head_end.sh` (scale-0.25 media, 30 s cycle, M14_RTSP_BASE=rtsp://127.0.0.1:8556); log: host_player.log (includes TR-34 trace lines).
All 14 checks OK: catalogue over libcurl, live start 2.3 s, EPG (8699 programmes), own PAT/PMT result attributed to requestId, rewind 2.2 s with delay 35.3 s,
quality switch in rewind keeps rewind (indicator Low only after presentation), Go Live keeps quality, zap, volume/mute retained, null surface -> Idle, reattach -> Live.
Limits: single run; fake sinks; render observation is a clock-scheduled callback not yet validated against visible timecode; not an Android/TIF result.
