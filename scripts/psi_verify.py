#!/usr/bin/env python3
"""TC-I05: capture the transport stream actually received over RTSP/RTP (live and historical, High and Low) and compare the
project parser (psi_dump) with the independent inspector ffprobe. Usage: psi_verify.py HOST RTSP_PORT HTTP_PORT OUTDIR"""
import json, pathlib, subprocess, sys, time, urllib.request

host, port, http, out = sys.argv[1], sys.argv[2], sys.argv[3], pathlib.Path(sys.argv[4]); out.mkdir(parents=True, exist_ok=True)
root = pathlib.Path(__file__).resolve().parents[1]
clock = json.load(urllib.request.urlopen(f"http://{host}:{http}/v1/clock", timeout=3)); inst = clock["instance"]; live = clock["livePositionUs"]
cases = [("live_high", "high", "live"), ("live_low", "low", "live"), ("hist_high", "high", f"at/{live // 2}"), ("hist_low", "low", f"at/{live // 3}")]
rows = []; allok = True
for i, (name, q, sel) in enumerate(cases):
    ts = out / f"{name}.ts"
    cmd = ["gst-launch-1.0", "rtspsrc", f"location=rtsp://{host}:{port}/v1/play/svc-one/{q}/{inst}.psi{i}/{sel}", "protocols=udp", "latency=150", "!", "rtpmp2tdepay", "!", "filesink", f"location={ts}"]
    p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); time.sleep(7); p.kill(); p.wait()
    own = json.loads(subprocess.run([str(root / "build/native/psi_dump"), str(ts)], capture_output=True, text=True).stdout.strip().splitlines()[-1])
    ff = json.loads(subprocess.run(["ffprobe", "-v", "error", "-print_format", "json", "-show_programs", "-show_streams", str(ts)], capture_output=True, text=True).stdout)
    prog = ff["programs"][0]
    exp_streams = sorted((int(s["id"], 16), s["codec_name"]) for s in ff["streams"])
    own_streams = sorted((s["pid"], {27: "h264", 15: "aac"}.get(s["streamType"], "?")) for s in own["streams"])
    ok = (own.get("status") == "valid" and own["programs"] == [{"program": prog["program_num"], "pmtPid": prog["pmt_pid"]}] and own["selectedProgram"] == prog["program_num"] and own_streams == exp_streams)
    allok &= ok
    rows.append({"case": name, "bytes": ts.stat().st_size, "own": {"programs": own["programs"], "pcrPid": own["pcrPid"], "streams": own_streams}, "ffprobe": {"program": prog["program_num"], "pmtPid": prog["pmt_pid"], "streams": exp_streams}, "match": ok})
    print(("PASS " if ok else "FAIL ") + name, own_streams, "pcr", own["pcrPid"])
(out / "psi_verify.json").write_text(json.dumps(rows, indent=1)); sys.exit(0 if allok else 1)
