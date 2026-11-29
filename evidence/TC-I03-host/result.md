# TC-I03 (protocol level): RTSP 1.0 over TCP transcript, `scripts/rtsp_probe.py`
12 checks: DESCRIBE live/historical 200 with SDP `m=video 0 RTP/AVP 33`, `a=rtpmap:33 MP2T/90000`, `a=type:broadcast`, `a=range:npt=now-` (live, no seekable range advertised);
unknown service/quality 404, stale or foreign instance in the request id 404, future and negative targets 457, malformed target 400, path traversal rejected.
Raw transcript: rtsp_transcript.txt. NOT EXECUTED: packet capture (pcap) of RTSP/RTP (needs root for tcpdump), and the <= 2 s obsolete-delivery cessation measured on the wire;
server-side session counters (activeSessions) show 0 after release (TC-A09).
