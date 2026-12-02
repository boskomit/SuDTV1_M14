#!/usr/bin/env python3
"""TC-A10 / NFR-21 on the Android runtime: play live for N minutes (default 30) without any viewer action and analyse the
device log. Records: unexpected state changes (anything but Live), stalls (gap > 3 s between presented-position samples),
presented-position progress across programme/cycle boundaries (every position trace must advance), crashes.
Usage: continuity.py OUT.json [minutes] [cycleSeconds]   (cycleSeconds = playlist cycle of the prepared media, to count boundaries)"""
import json, re, subprocess, sys, time

def adb(*a): return subprocess.run(["adb"] + list(a), capture_output=True, text=True).stdout

def main():
    out = sys.argv[1]; minutes = float(sys.argv[2]) if len(sys.argv) > 2 else 30.0; cycle = float(sys.argv[3]) if len(sys.argv) > 3 else 30.0
    adb("shell", "am", "force-stop", "rs.m14.iptv"); adb("logcat", "-c")
    adb("shell", "am", "start", "-n", "rs.m14.iptv/.LiveActivity")
    t0 = time.time(); time.sleep(minutes * 60)
    log = adb("logcat", "-d", "-v", "epoch", "-s", "M14STATE:I", "M14TRACE:I", "M14EVT:I", "AndroidRuntime:E")
    states, stalls, pos, fatal = [], [], [], []
    for l in log.splitlines():
        m = re.match(r"\s*(\d+\.\d+)\s+\d+\s+\d+\s+(\w) (\S+)\s*: (.*)", l)
        if not m: continue
        t, lvl, tag, msg = float(m.group(1)), m.group(2), m.group(3), m.group(4)
        if tag == "M14STATE": states.append((t, msg))
        elif tag == "M14TRACE" and "ev=stall" in msg: stalls.append((t, msg))
        elif tag == "M14TRACE" and "ev=position" in msg:
            c = re.search(r"content_us=(-?\d+)", msg)
            if c: pos.append((t, int(c.group(1))))
        elif tag == "AndroidRuntime": fatal.append(msg)
    first_live = next((i for i, s in enumerate(states) if "state=live" in s[1]), len(states))   # states before the first Live are start-up, not interruptions
    nonlive = [s for s in states[first_live:] if "state=live" not in s[1] and "state=starting" not in s[1]]
    adv = all(b[1] > a[1] for a, b in zip(pos, pos[1:]))
    span_s = (pos[-1][1] - pos[0][1]) / 1e6 if len(pos) > 1 else 0
    res = {"minutes": minutes, "stateChanges": [s[1] for s in states], "unexpectedStates": [s[1] for s in nonlive], "stalls": [s[1] for s in stalls],
           "positionSamples": len(pos), "positionAlwaysAdvances": adv, "contentSpanS": round(span_s, 1),
           "cycleBoundariesCrossed": int(span_s // cycle), "programmeBoundariesApprox": int(span_s // (cycle / 3)), "crashes": fatal,
           "pass": (not nonlive) and (not stalls) and adv and not fatal and span_s >= minutes * 60 * 0.95}
    json.dump(res, open(out, "w"), indent=1); print({k: v for k, v in res.items() if k != "stateChanges"})
main()
