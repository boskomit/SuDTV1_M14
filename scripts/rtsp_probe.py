#!/usr/bin/env python3
"""TC-I03 protocol transcript: raw RTSP 1.0 over TCP against the streaming process. Checks status codes for valid and invalid
resource URIs and the SDP (MP2T/90000, payload type 33, no arbitrary live NPT range). Usage: rtsp_probe.py HOST PORT HTTP_PORT OUT.txt"""
import json, socket, sys, urllib.request

host, port, http, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
clock = json.load(urllib.request.urlopen(f"http://{host}:{http}/v1/clock", timeout=3))
inst, live_us = clock["instance"], clock["livePositionUs"]
log, res = [], []

def rtsp(method, path, extra="", seq=[1]):
    s = socket.create_connection((host, port), timeout=5)
    req = f"{method} rtsp://{host}:{port}{path} RTSP/1.0\r\nCSeq: {seq[0]}\r\nUser-Agent: m14-probe\r\n{extra}\r\n"
    seq[0] += 1; s.sendall(req.encode()); data = b""
    try:
        while b"\r\n\r\n" not in data: data += s.recv(4096)
        head, _, body = data.partition(b"\r\n\r\n")
        cl = [int(l.split(b":")[1]) for l in head.split(b"\r\n") if l.lower().startswith(b"content-length")]
        while cl and len(body) < cl[0]: body += s.recv(4096)
    finally: s.close()
    log.append(">>> " + req.replace("\r\n", "\n").strip() + "\n<<< " + head.decode().replace("\r\n", "\n") + ("\n\n" + body.decode(errors="replace") if body else "") + "\n")
    return int(head.split(b" ")[1]), body.decode(errors="replace")

def check(name, got, want):
    ok = got == want; res.append(ok); log.append(f"CHECK {'PASS' if ok else 'FAIL'}: {name}: got {got}, want {want}\n")

base = f"/v1/play/svc-one/high/{inst}.probe"
st, sdp = rtsp("DESCRIBE", f"{base}1/live", "Accept: application/sdp\r\n"); check("DESCRIBE live", st, 200)
check("SDP carries MP2T/90000", "MP2T/90000" in sdp, True)
check("SDP payload type 33", "m=video" in sdp and " 33" in sdp.split("m=video")[1].split("\r\n")[0], True)
rng = [l for l in sdp.splitlines() if l.startswith("a=range")]
check("SDP is a live broadcast: type:broadcast and a=range:npt=now- (no seekable NPT range advertised)", ("a=type:broadcast" in sdp) and all(r.strip() == "a=range:npt=now-" for r in rng), True)
st, _ = rtsp("DESCRIBE", f"{base}2/at/{live_us // 2}", "Accept: application/sdp\r\n"); check("DESCRIBE historical", st, 200)
st, _ = rtsp("DESCRIBE", f"/v1/play/nosuch/high/{inst}.p3/live"); check("unknown service", st, 404)
st, _ = rtsp("DESCRIBE", f"/v1/play/svc-one/ultra/{inst}.p4/live"); check("unknown quality", st, 404)
st, _ = rtsp("DESCRIBE", f"/v1/play/svc-one/high/stale-instance.p5/live"); check("stale/foreign instance in request id", st, 404)
st, _ = rtsp("DESCRIBE", f"{base}6/at/{live_us + 3600 * 10**6}"); check("future target", st, 457)
st, _ = rtsp("DESCRIBE", f"{base}7/at/-5"); check("negative target", st, 457)
st, _ = rtsp("DESCRIBE", f"{base}8/at/abc"); check("malformed target", st, 400)
st, _ = rtsp("DESCRIBE", "/v1/play/svc-one/high/../../etc/passwd"); check("path traversal attempt", st in (400, 404), True)
open(out, "w").write("\n".join(log) + f"\nSUMMARY: {sum(res)}/{len(res)} checks passed\n")
print(f"{sum(res)}/{len(res)} checks passed"); sys.exit(0 if all(res) else 1)
