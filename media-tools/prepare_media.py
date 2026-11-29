#!/usr/bin/env python3
"""Generate synthetic aligned High/Low SPTS assets, random-access index and
manifest (TR-17, TR-18). Stdlib only; needs ffmpeg/ffprobe. Output is kept out
of Git (media/). Usage: prepare_media.py [--config C] [--out DIR] [--scale F]
--scale shortens all programme durations (smoke runs) but never below 4 s."""
import argparse, hashlib, json, subprocess, sys
from pathlib import Path

FPS = 25
GOP = FPS  # closed GOP / IDR every 1 s


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"command failed: {' '.join(cmd)}\n{r.stderr[-2000:]}")
    return r.stdout


def sha256(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


BITS_T, BITS_P = 14, 4  # machine-readable timecode: frame number (14 bits) + programme index (4 bits)


def barcode_filters(width, height, prog_idx):
    """Visible binary strip along the bottom edge: LSB-first frame number, then programme index.
    Used as the independent oracle for presented-position checks (TR-28, TC-I04)."""
    n = BITS_T + BITS_P
    bw = width // n
    y = height - 24
    f = [f"drawbox=x=0:y={y}:w={bw * n}:h=24:color=black:t=fill"]
    for i in range(BITS_T):
        f.append(f"drawbox=x={i * bw}:y={y}:w={bw}:h=24:color=white:t=fill:enable='gte(mod(floor(round(t*{FPS})/pow(2,{i})),2),1)'")
    for i in range(BITS_P):
        if (prog_idx >> i) & 1:
            f.append(f"drawbox=x={(BITS_T + i) * bw}:y={y}:w={bw}:h=24:color=white:t=fill")
    return ",".join(f)


def generate(cfg, prog, qname, q, out, dur, prog_idx):
    ts = cfg["mpegts"]
    # Visible timecode of local asset time; audio = tone with a 100 ms beep at each second start.
    text = f"{prog['assetId']} {qname} %{{pts\\:hms}}"
    vf = (f"testsrc2=size={q['width']}x{q['height']}:rate={FPS},"
          f"drawtext=text='{text}':fontsize={q['height']//12}:fontcolor=white:box=1:boxcolor=black@0.6:x=20:y=20,"
          + barcode_filters(q['width'], q['height'], prog_idx))
    af = (f"sine=frequency={prog['tone']}:sample_rate=48000,"
          f"volume='if(lt(mod(t,1),0.1),1,0.2)':eval=frame")
    dst = out / f"{prog['assetId']}_{qname}.ts"
    run(["ffmpeg", "-hide_banner", "-y", "-f", "lavfi", "-i", vf, "-f", "lavfi", "-i", af,
         "-t", str(dur), "-c:v", "libx264", "-profile:v", "high", "-pix_fmt", "yuv420p",
         "-b:v", f"{q['videoKbps']}k", "-maxrate", f"{q['videoKbps']}k", "-bufsize", f"{q['videoKbps']*2}k",
         "-g", str(GOP), "-keyint_min", str(GOP), "-sc_threshold", "0",
         "-x264-params", f"repeat-headers=1:open-gop=0:keyint={GOP}:min-keyint={GOP}",
         "-c:a", "aac", "-b:a", f"{q['audioKbps']}k", "-ar", "48000", "-ac", "2",
         "-f", "mpegts", "-mpegts_start_pid", str(ts["videoPid"]), "-mpegts_pmt_start_pid", str(ts["pmtPid"]),
         "-mpegts_service_id", str(ts["programNumber"]), "-pcr_period", "40", "-muxdelay", "0", "-muxpreload", "0",
         str(dst)])
    return dst


def probe(path):
    j = json.loads(run(["ffprobe", "-v", "error", "-print_format", "json", "-show_format",
                        "-show_streams", "-show_programs", str(path)]))
    return j


def keyframes(path):
    """Video random-access points: (pts seconds relative to first video PTS, byte pos)."""
    j = json.loads(run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-print_format", "json",
                        "-show_entries", "packet=pts_time,pos,flags", str(path)]))
    pk = j["packets"]
    t0 = min(float(p["pts_time"]) for p in pk)
    return [{"timeUs": round((float(p["pts_time"]) - t0) * 1e6), "pos": int(p["pos"])}
            for p in pk if "K" in p["flags"]]


def decoded_idrs(path):
    """Independent check (TR-18): decode the video and list frames that are really key (I) frames."""
    j = json.loads(run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-print_format", "json",
                        "-show_entries", "frame=pts_time,key_frame,pict_type", str(path)]))
    fr = j["frames"]
    t0 = min(float(f["pts_time"]) for f in fr)
    return sorted(round((float(f["pts_time"]) - t0) * 1e6) for f in fr if f.get("key_frame") == 1 and f.get("pict_type") == "I")


def verify(path, q, expected_dur, cfg):
    j = probe(path)
    v = [s for s in j["streams"] if s["codec_type"] == "video"][0]
    a = [s for s in j["streams"] if s["codec_type"] == "audio"][0]
    errs = []
    if v["codec_name"] != "h264" or v["pix_fmt"] != "yuv420p": errs.append("video codec")
    if a["codec_name"] != "aac" or a["sample_rate"] != "48000" or a["channels"] != 2: errs.append("audio codec")
    if (v["width"], v["height"]) != (q["width"], q["height"]): errs.append("size")
    if v["r_frame_rate"] != f"{FPS}/1": errs.append("fps")
    if (v["id"], a["id"]) != (hex(cfg["mpegts"]["videoPid"]), hex(cfg["mpegts"]["audioPid"])): errs.append(f"pids {v['id']} {a['id']}")
    dur = float(j["format"]["duration"])
    if abs(dur - expected_dur) > 0.25: errs.append(f"duration {dur}")
    kf = keyframes(path)
    dec = decoded_idrs(path)
    if [k["timeUs"] for k in kf] != dec: errs.append("index differs from decoded I frames")
    if a.get("profile") not in ("LC", None) and a.get("profile") != "LC": errs.append("AAC profile " + str(a.get("profile")))
    gaps = {kf[i + 1]["timeUs"] - kf[i]["timeUs"] for i in range(len(kf) - 1)}
    if any(abs(g - 1_000_000) > 1000 for g in gaps): errs.append(f"GOP gaps {sorted(gaps)}")
    return errs, kf, dur


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--config", default="config/broadcast.json")
    ap.add_argument("--out", default="media")
    ap.add_argument("--scale", type=float, default=1.0)
    a = ap.parse_args()
    cfg = json.loads(Path(a.config).read_text())
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    manifest = {"schemaVersion": 1, "assets": []}
    failed = False
    for svc in cfg["services"]:
        for pi, prog in enumerate(svc["programmes"]):
            dur = max(4, round(prog["durationSec"] * a.scale))
            prog["durationSec"] = dur
            for qn, q in cfg["variants"].items():
                p = generate(cfg, prog, qn, q, out, dur, pi)
                errs, kf, d = verify(p, q, dur, cfg)
                idx = {"assetHash": sha256(p), "assetId": prog["assetId"], "quality": qn,
                       "durationUs": round(d * 1e6), "entries": kf}
                (out / f"{prog['assetId']}_{qn}.index.json").write_text(json.dumps(idx))
                manifest["assets"].append({"service": svc["id"], "assetId": prog["assetId"], "quality": qn,
                                           "file": p.name, "sha256": idx["assetHash"], "durationSec": dur,
                                           "keyframes": len(kf), "errors": errs})
                print(("FAIL " if errs else "ok   ") + p.name, errs or "")
                failed |= bool(errs)
    # cross-variant alignment (NFR-15): durations must agree within 100 ms
    by = {}
    for m in manifest["assets"]:
        by.setdefault(m["assetId"], []).append(json.loads((out / f"{m['assetId']}_{m['quality']}.index.json").read_text())["durationUs"])
    for k, v in by.items():
        if max(v) - min(v) > 100_000:
            print("FAIL alignment", k, v); failed = True
    (out / "manifest.json").write_text(json.dumps(manifest, indent=1))
    (out / "broadcast.json").write_text(json.dumps(cfg, indent=1))  # config with actual durations
    sys.exit(1 if failed else 0)


main()
