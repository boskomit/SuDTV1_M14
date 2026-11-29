# Host end-to-end run (real Controller + real GstPlayback + real m14_streamd, fake sinks)
Command: `build/native/host_player 127.0.0.1` against `m14_streamd` with scale-0.25 media (30 s cycle), log in host_player.log.
Observed: live start 2.2 s; rewind 30 s presented in 2.2 s with delay indicator 34.9 s (30 s + ~2 s content offset + switch time);
quality switch in rewind kept rewind mode and updated indicator only after presentation; Go Live kept quality; zap to svc-two;
no active server session after release; own PAT/PMT parser published results on every received stream.
Limits (honest): fake sinks; render time is a clock-scheduled callback, not validated against visible timecode; single run, not the 20-attempt sets;
this is NOT an Android/TIF result and not evidence for NFR latency targets.
