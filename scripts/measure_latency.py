#!/usr/bin/env python3
"""Drive the Live TV app through adb key events and measure operation latency from device logcat
(M14CMD = command issued by the UI, M14EVT = native core confirmed presentation). Records ALL attempts,
including failures; nothing is discarded or retried (NFR conventions). Usage: measure_latency.py OUT.json [N]
NOT an independent oracle: content position/accuracy needs the visible-timecode check (see docs/DEVIATIONS.md)."""
import json, re, subprocess, sys, time

ADB = ["adb"]
KEY = dict(DEL=67, LEFT=21, RIGHT=22, ENTER=66, SPACE=62, Q=45, DOWN=20, UP=19, DIGIT1=8, DIGIT2=9)

def sh(*a):
    return subprocess.run(ADB + list(a), capture_output=True, text=True).stdout

def key(*names, gap=0.35):
    for n in names:
        sh("shell", "input", "keyevent", str(KEY[n])); time.sleep(gap)

def events():
    out = sh("logcat", "-d", "-v", "epoch", "-s", "M14CMD:I", "M14EVT:I")
    ev = []
    for l in out.splitlines():
        m = re.match(r"\s*(\d+\.\d+)\s+\d+\s+\d+\s+I (M14CMD|M14EVT)\s*: (.*)", l)
        if m and (m.group(2) == "M14CMD" or m.group(3).startswith("presented")): ev.append((float(m.group(1)), m.group(2), m.group(3)))
    return ev

def attempt(kind, act, timeout=10.0):
    sh("logcat", "-c")
    act()
    t_end = time.time() + timeout
    while time.time() < t_end:
        ev = events()
        cmds = [e for e in ev if e[1] == "M14CMD"]
        pres = [e for e in ev if e[1] == "M14EVT" and cmds and e[0] >= cmds[-1][0]]
        if cmds and pres:
            return {"kind": kind, "ok": True, "latencyMs": round((pres[0][0] - cmds[-1][0]) * 1000), "evt": pres[0][2]}
        time.sleep(0.25)
    return {"kind": kind, "ok": False, "latencyMs": None, "evt": "no presentation within %.0f s" % timeout}

def settle(s=4): time.sleep(s)

def main():
    out = sys.argv[1]; n = int(sys.argv[2]) if len(sys.argv) > 2 else 20
    res = []
    sh("shell", "am", "force-stop", "rs.m14.iptv"); sh("shell", "am", "start", "-n", "rs.m14.iptv/.LiveActivity"); settle(9)
    for i in range(n):  # rewind (mode alternates: back to live between attempts is NOT counted)
        res.append(attempt("rewind", lambda: key("DEL", "ENTER"))); settle(3)
        key("SPACE"); settle(4)
    for i in range(n):  # quality switch in live mode
        res.append(attempt("quality_live", lambda: key("Q", "DOWN" if i % 2 == 0 else "UP", "ENTER"))); settle(3)
    key("DEL", "ENTER"); settle(5)
    for i in range(n):  # quality switch in rewind mode
        res.append(attempt("quality_rewind", lambda: key("Q", "DOWN" if i % 2 == 0 else "UP", "ENTER"))); settle(3)
    for i in range(n):  # go live from rewind
        key("DEL", "ENTER"); settle(5)
        res.append(attempt("golive", lambda: key("SPACE"))); settle(3)
    for i in range(n):  # channel change (single, non-rapid selections)
        res.append(attempt("zap", lambda: key("UP"))); settle(3)
    json.dump(res, open(out, "w"), indent=1)
    for kind in dict.fromkeys(r["kind"] for r in res):
        rs = [r for r in res if r["kind"] == kind]
        ok = [r["latencyMs"] for r in rs if r["ok"]]
        lim = 3000 if kind == "zap" else 5000
        print(f"{kind}: {len(ok)}/{len(rs)} presented; <= {lim} ms: {sum(1 for x in ok if x <= lim)}/{len(rs)}; median {sorted(ok)[len(ok)//2] if ok else None} ms; max {max(ok) if ok else None}")

main()
