#!/usr/bin/env python3
"""TC-A09 driver: 100 mixed sequential and superseding operations through the UI keys, then release the
session and require zero active server sessions. Records the server session count after each op.
Usage: stress_ops.py OUT.json [N=100]"""
import json, random, subprocess, sys, time, urllib.request

ADB = ["adb"]
K = dict(DEL=67, LEFT=21, ENTER=66, SPACE=62, Q=45, DOWN=20, UP=19, HOME=3)
def sh(*a): return subprocess.run(ADB + list(a), capture_output=True, text=True).stdout
def key(*ns, gap=0.25):
    for n in ns: sh("shell", "input", "keyevent", str(K[n])); time.sleep(gap)
def sessions():
    try: return json.load(urllib.request.urlopen("http://127.0.0.1:8081/v1/clock", timeout=2))["activeSessions"]
    except Exception as e: return -1

OPS = {
  "zap": lambda: key("UP"),
  "rewind": lambda: key("DEL", "ENTER"),
  "quality": lambda: key("Q", "DOWN", "ENTER"),
  "golive": lambda: key("SPACE"),
  "supersede_zap_zap": lambda: key("UP", "UP"),               # rapid: latest wins, rate-limited
  "supersede_rewind_golive": lambda: (key("DEL", "ENTER", gap=0.1), key("SPACE", gap=0.1)),
  "supersede_zap_golive": lambda: (key("UP", gap=0.1), key("SPACE", gap=0.1)),
}

def main():
    out = sys.argv[1]; n = int(sys.argv[2]) if len(sys.argv) > 2 else 100
    random.seed(14)
    sh("shell", "am", "force-stop", "rs.m14.iptv"); sh("shell", "am", "start", "-n", "rs.m14.iptv/.LiveActivity"); time.sleep(9)
    log = []; max_s = 0
    for i in range(n):
        op = random.choice(list(OPS))
        OPS[op](); time.sleep(random.choice([1.0, 2.5, 4.0]))
        s = sessions(); max_s = max(max_s, s)
        log.append({"i": i, "op": op, "serverSessions": s})
    time.sleep(6)
    alive = sh("shell", "pidof", "rs.m14.iptv").strip()
    fatal = sh("logcat", "-d", "-b", "crash")
    key("HOME"); time.sleep(1); sh("shell", "am", "force-stop", "rs.m14.iptv")  # release the session
    t0 = time.time(); left = sessions()
    while left != 0 and time.time() - t0 < 10: time.sleep(0.25); left = sessions()
    res = {"ops": n, "maxConcurrentServerSessions": max_s, "appAliveBeforeRelease": bool(alive),
           "crashLogBytes": len(fatal.strip()), "sessionsAfterRelease": left, "releaseWaitS": round(time.time() - t0, 2), "log": log}
    json.dump(res, open(out, "w"), indent=1)
    print({k: v for k, v in res.items() if k != "log"})
main()
