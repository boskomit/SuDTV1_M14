# NFR-14 A/V synchronization (host runtime, independent cues)
`build/native/host_avsync`: video cue = frame whose burned-in frame number is a multiple of 25; audio cue = onset of the 100 ms loud beep at each second start (`prepare_media.py`).
Both presentation instants come from the pipeline clock at the sinks (audio: sink pad buffer running time + sample offset; video: frame running time). Paired by nearest time.
Live/high, live/low, historical/low, historical/high: 14 cue pairs each, 56 total, worst |skew| 19 ms (limit 150 ms, >= 10 cues).
Limits: host runtime with fake sinks (the clock instant is the scheduled presentation instant, not a microphone/camera capture); Android audio output not measured here.
