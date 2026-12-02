# TC-G03 (partial, host loopback) — NOT a full PASS
Run on host with gst-launch rtspsrc (GStreamer 1.24.2) against m14_streamd, scale-0.25 media (cycle 30 s).
Observed (actual):
- RTSP 1.0 DESCRIBE/SETUP/PLAY over TCP, RTP/UDP, `rtpmp2tdepay` output parses as MPEG-TS: H.264 1280x720 (PID 0x100) + AAC (PID 0x101).
- Own parser (`psi_dump`) on the received TS: program 1, PMT PID 32, PCR PID 256, streams 0x1B/0x0F.
- Historical request `/at/8000000` (low): server chose IDR at 8.000 s of one-a, crossed into one-b after 2 s;
  video PTS contiguous at 40 ms (299 frames, no backward jumps), audio gap-free (558 packets).
- Anchor published while the session was active (firstVideoPts90k measured from emitted PES), 404 for unknown id and after TEARDOWN.
Not verified: independent rendered-frame timing (no player yet), cycle boundary, High/Low alignment, cleanup <= 2 s timing, wire capture (pcap).
