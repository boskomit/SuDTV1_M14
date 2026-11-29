# TC-I04 / TC-G02 (host level): presented position vs an independent timecode oracle
Oracle: a 14-bit frame number + 4-bit programme index burned into every frame as a binary strip by `media-tools/prepare_media.py`, read from the
decoded luma plane at the frame's presentation instant, plus the configured timeline arithmetic (cycle chosen nearest to the estimate).
It does not use any receiver estimate. Command: `build/native/host_timecode run.json` (fake sinks, real head-end and real Receiver/GStreamer stack).
Observed (two consecutive runs, 24-25 live frames compared each): estimate vs timecode max error 0 ms (live, rewind, after quality switch, after Go Live);
NFR-09 first frame after rewind 0.27 s from the independent target (limit 2 s); NFR-10 0.14-0.16 s (limit 2 s).
Findings fixed on the way (all found by this oracle): server reported the indexed IDR instead of the IDR actually sent (1 s error), seek landed on the next IDR
(now byte seek from the index), asset-local time base was min(A/V) instead of the first video frame (21 ms), PES/TS pairing needs exact per-buffer pairing (B-pyramid PTS patterns repeat).
Limits: host, fake sinks, scale-0.25 media; not an Android/TIF measurement; the rendered-frame instant is a clock-scheduled callback at the sink pad.
