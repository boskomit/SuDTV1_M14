# Operation latency on the Android TV emulator (TC-A01/A04/A06/A07 latency parts)
`scripts/measure_latency.py`, 20 attempts per series, every attempt recorded (none discarded or retried), device log timestamps:
command = UI log `M14CMD`, presentation = `M14EVT presented` (native core confirmed actual presentation with a validated anchor/PTS mapping).
rewind 20/20 <= 5 s (median 719 ms, max 739); quality live 20/20 (715/760); quality rewind 20/20 (703/728); Go Live 20/20 (722/817); channel change 20/20 <= 3 s (716/738).
Limits: emulator + loopback network, short media; presentation instant is the native confirmation, not an external camera; NFR targets are for the reference environment only.
