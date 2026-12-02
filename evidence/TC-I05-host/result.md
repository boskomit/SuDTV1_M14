# TC-I05: own PAT/PMT parser vs ffprobe on the transport stream actually received over RTSP/RTP
`scripts/psi_verify.py`: live and historical, High and Low (4 captures of ~7 s taken after `rtpmp2tdepay`, i.e. the received TS, not the source files).
For each: program-to-PMT mapping, selected program, elementary stream PIDs and types from `psi_dump` equal ffprobe's. Result in psi_verify.json (all match).
Per-operation attribution (requestId/service/quality in every parser result) is exercised by host_player and the Android traces.
NOT EXECUTED: malformed/missing-table injection on a live stream (covered by unit fixtures TC-U04 only); latency of the result (<= 2 s) is covered by trace timestamps, not asserted here.
