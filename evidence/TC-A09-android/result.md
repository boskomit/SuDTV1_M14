# TC-A09 on the Android TV emulator: 100 mixed sequential and superseding operations
`scripts/stress_ops.py` (seed 14): 9 rewind, 20 quality, 19 Go Live, 14 zap, 14 rapid zap pairs, 15 rewind+Go Live and 9 zap+Go Live supersessions, sent as key events.
Result: app alive, 0 crash-log bytes, no unavailable state, server-side active sessions sampled after every operation: always exactly 1 (max 1, never an orphan);
after releasing the session (HOME + force-stop) 0 active sessions at the first poll (limit: 2 s, NFR-19/20).
Note: a first attempt was invalidated because the host suspended during the run (systemd-logind 19:02:23); it was discarded and rerun on a freshly booted emulator with sleep inhibited.
Limits: loopback network, short media, sampling at operation granularity, no heap limit imposed (NFR-20).
