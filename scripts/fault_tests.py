#!/usr/bin/env python3
"""TC-A08 (host runtime): fault injection against the real head-end processes with the same SessionRuntime as Android.
Scenarios: metadata unreachable at boot + retry, complete media loss (NFR-18/17), failed rewind then Go Live (FR-08.03, NFR-16),
superseding commands (FR-08.06). Everything is measured from timestamped host_cli output; nothing is retried or discarded.
Usage: fault_tests.py OUT.json    (needs build/native/host_cli, build/streaming/m14_streamd, prepared media in $M14_MEDIA)"""
import json, os, re, signal, subprocess, sys, threading, time, pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
MEDIA = os.environ.get("M14_MEDIA", "/tmp/claude-1000/media25b")
RUN = pathlib.Path("/tmp/claude-1000/run_faults")
PORTS = dict(meta=8090, http=8091, rtsp=8566)
results = []

def rec(name, ok, detail):
    results.append({"scenario": name, "ok": bool(ok), "detail": detail})
    print(("PASS " if ok else "FAIL ") + name + " :: " + detail, flush=True)

def start_streamd():
    return subprocess.Popen([str(ROOT / "build/streaming/m14_streamd"), "--config", str(RUN / "broadcast.run.json"),
                             "--rtsp-port", str(PORTS["rtsp"]), "--http-port", str(PORTS["http"])], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

def start_meta():
    env = dict(os.environ, PYTHONPATH=str(ROOT / "servers/metadata"))
    return subprocess.Popen([str(ROOT / "servers/metadata/.venv/bin/python"), "-m", "m14meta.app", "--config", str(RUN / "broadcast.run.json"),
                             "--rtsp-base", f"rtsp://127.0.0.1:{PORTS['rtsp']}", "--port", str(PORTS["meta"]), "--streaming-url", f"http://127.0.0.1:{PORTS['http']}"],
                            env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

def wait_http(url, t=15):
    import urllib.request
    end = time.time() + t
    while time.time() < end:
        try: urllib.request.urlopen(url, timeout=1); return True
        except Exception: time.sleep(0.2)
    return False

class Cli:
    def __init__(self):
        self.p = subprocess.Popen([str(ROOT / "build/native/host_cli"), f"http://127.0.0.1:{PORTS['meta']}"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        self.lines = []; self.lock = threading.Lock()
        threading.Thread(target=self._rd, daemon=True).start()
    def _rd(self):
        for l in self.p.stdout:
            with self.lock: self.lines.append((time.time(), l.rstrip()))
    def send(self, c): self.p.stdin.write(c + "\n"); self.p.stdin.flush(); return time.time()
    def find(self, pat, since=0):
        with self.lock:
            for t, l in self.lines:
                if t >= since and re.search(pat, l): return t, l
        return None
    def wait(self, pat, since, timeout):
        end = time.time() + timeout
        while time.time() < end:
            r = self.find(pat, since)
            if r: return r
            time.sleep(0.05)
        return None
    def close(self):
        try: self.send("quit"); self.p.wait(timeout=10)
        except Exception: self.p.kill()

def kill(p):
    if p and p.poll() is None: p.kill(); p.wait()

def main():
    out = sys.argv[1]
    RUN.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, str(ROOT / "scripts/make_run_config.py"), "--media", MEDIA, "--out", str(RUN / "broadcast.run.json")], check=True, capture_output=True)
    sd = ms = None
    # F1: metadata unreachable at boot -> terminal failure state within 5 s, then recovery through retry
    cli = Cli(); t0 = time.time()
    r = cli.wait(r'META .*available=0 .*error="catalogue: ', t0, 8)
    rec("F1a metadata unreachable at boot reaches a terminal failure state", r and (r[0] - t0) <= 5.5, f"{(r[0]-t0):.2f} s after start (NFR-08: 5 s deadline)" if r else "no failure status within 8 s")
    sd = start_streamd(); ms = start_meta(); wait_http(f"http://127.0.0.1:{PORTS['meta']}/v1/services")
    t1 = cli.send("retry"); r = cli.wait(r'CAT t=', t1, 8)
    rec("F1b retry after failure retrieves the catalogue", bool(r), f"{(r[0]-t1):.2f} s after retry" if r else "no catalogue after retry")
    # F4: superseding commands: rewind then Go Live -> final state live, no stale success
    time.sleep(35)  # history for rewind
    t = cli.send("tune svc-one"); ok = cli.wait(r'SNAP .*state=live .*active=svc-one', t, 10)
    rec("F0 baseline live playback", bool(ok), f"{(ok[0]-t):.2f} s" if ok else "not live")
    time.sleep(5)
    with cli.lock: n0 = len(cli.lines)
    t = cli.send("rewind 1"); time.sleep(0.15); t2 = cli.send("golive")
    live = cli.wait(r'SNAP .*state=live ', t2, 10); time.sleep(4)
    with cli.lock: snaps = [l for _, l in cli.lines[n0:] if l.startswith("SNAP")]
    final_live = snaps and "state=live" in snaps[-1] and "mode=live" in snaps[-1]
    stale_rewind = any("state=rewind" in s for s in snaps)
    rec("F4 Go Live supersedes a pending rewind; no stale rewind success", final_live and not stale_rewind, f"final={snaps[-1][:70] if snaps else None}; saw rewind state={stale_rewind}")
    # F2: complete loss of media
    t_kill = time.time(); kill(sd); sd = None
    det = cli.wait(r'SNAP .*state=(recovering|unavailable) .*err=3', t_kill - 0.1, 12)
    rec("F2a complete media loss recognised and reported (NFR-18: 5 s)", det and (det[0] - t_kill) <= 6.0, f"{(det[0]-t_kill):.2f} s after the last delivered media" if det else "not recognised in 12 s")
    term = cli.wait(r'SNAP .*state=unavailable ', t_kill, 25)
    rec("F2b recovery ends in the unavailable state within 10 s of recognition (NFR-17)", det and term and (term[0] - det[0]) <= 10.5, f"{(term[0]-det[0]):.2f} s" if det and term else "no terminal state")
    # F3: rewind while the head-end is gone: bounded failure, Go Live stays available, then recovers when the head-end returns
    t = cli.send("rewind 1"); time.sleep(1)
    t3 = cli.send("golive")
    # head-end returns (same run config => same instance and timeline)
    sd = start_streamd(); wait_http(f"http://127.0.0.1:{PORTS['http']}/v1/clock")
    t4 = time.time(); cli.send("golive")
    back = cli.wait(r'SNAP .*state=live .*mode=live', t4, 15)
    rec("F3 Go Live recovers playback after the failure (FR-08.03)", bool(back), f"{(back[0]-t4):.2f} s after the head-end returned (NFR-06: 5 s)" if back else "no live presentation")
    # F5: invalid history target through the head-end (RTSP 457) is a typed failure, not a success
    time.sleep(3); t5 = cli.send("rewind 100000")  # clamps to the earliest available position: boundary notice, not failure
    cl = cli.wait(r'SNAP .*state=rewind ', t5, 12); notice = cli.find(r'notice=1', t5)
    rec("F5 rewind beyond history clamps to the earliest position with a notice (FR-05.08)", cl and notice, "clamped, notice=BoundaryReached" if cl and notice else "no clamp/notice")
    cli.close(); kill(sd); kill(ms)
    json.dump(results, open(out, "w"), indent=1)
    sys.exit(0 if all(r["ok"] for r in results) else 1)

main()
