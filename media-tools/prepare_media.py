#!/usr/bin/env python3
"""Generate synthetic aligned High/Low SPTS assets, random-access index and
manifest (TR-17, TR-18). Stdlib only; needs ffmpeg/ffprobe. Output is kept out
of Git (media/). Usage: prepare_media.py [--config C] [--out DIR] [--scale F]
--scale shortens all programme durations (smoke runs) but never below 4 s.
IMPORT mode: prepare_media.py --source DIR [--lineup FILE] imports the user's own videos (every video file in DIR)
instead of generating synthetic ones. Optional lineup.json in DIR assigns files to services:
  {"services": [{"name": "Sport", "files": ["a.mp4", "b.mp4"]}, {"name": "Nature", "files": ["c.mp4"]}]}
Without it the files are dealt out alternately to the two services of config/broadcast.json."""
import argparse, hashlib, json, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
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


def generate(cfg, prog, qname, q, out, dur, prog_idx, mark_video):
    ts = cfg["mpegts"]
    # Visible timecode of local asset time; audio = tone with a 100 ms beep at each second start.
    text = f"{prog['assetId']} {qname} %{{pts\\:hms}}"
    tc = (f",drawtext=text='{text}':fontsize={q['height']//12}:fontcolor=white:box=1:boxcolor=black@0.6:x=20:y=20,"
          + barcode_filters(q['width'], q['height'], prog_idx)) if mark_video else ""
    if prog.get("source"):
        # IMPORT mode: the programme comes from a user supplied file. Both qualities are derived from the same
        # master (identical content and duration, NFR-15), re-encoded to the contract profile.
        # A source without audio gets silence so the PID layout stays the contract one.
        w, h = q['width'], q['height']
        inputs = ["-i", prog["source"]]
        vf = (f"[0:v:0]scale={w}:{h}:force_original_aspect_ratio=decrease,pad={w}:{h}:(ow-iw)/2:(oh-ih)/2,"
              f"setsar=1,fps={FPS},setpts=PTS-STARTPTS{tc}[v]")
        if prog["hasAudio"]:
            af = "[0:a:0]aresample=48000,aformat=channel_layouts=stereo,asetpts=PTS-STARTPTS[a]"
        else:
            inputs += ["-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo"]
            af = "[1:a]anull[a]"
        src_args = inputs + ["-filter_complex", f"{vf};{af}", "-map", "[v]", "-map", "[a]"]
        preset = ["-preset", "veryfast"]
    else:
        vf = f"testsrc2=size={q['width']}x{q['height']}:rate={FPS}{tc}"
        af = (f"sine=frequency={prog['tone']}:sample_rate=48000,"
              f"volume='if(lt(mod(t,1),0.1),1,0.2)':eval=frame")
        src_args = ["-f", "lavfi", "-i", vf, "-f", "lavfi", "-i", af]
        preset = []
    dst = out / f"{prog['assetId']}_{qname}.ts"
    run(["ffmpeg", "-hide_banner", "-y", "-nostdin"] + src_args + preset +
        ["-t", str(dur), "-c:v", "libx264", "-profile:v", "high", "-pix_fmt", "yuv420p",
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


VIDEO_EXT = {".mp4", ".mkv", ".mov", ".webm", ".avi", ".m4v", ".ts", ".mpg", ".mpeg"}


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")[:24] or "prog"


def import_lineup(cfg, src, lineup_path):
    """Replace the synthetic programmes of cfg by the user's files (duration = whole seconds of the source)."""
    src = Path(src)
    files = sorted(f for f in src.iterdir() if f.is_file() and f.suffix.lower() in VIDEO_EXT)
    lp = Path(lineup_path) if lineup_path else src / "lineup.json"
    if lp.exists():
        plan = json.loads(lp.read_text())["services"]
        groups = [[src / n for n in g["files"]] for g in plan]
        names = [g.get("name") for g in plan]
    else:
        n = len(cfg["services"])
        groups = [files[i::n] for i in range(n)]
        names = [None] * n
    if not any(groups):
        sys.exit(f"no video files found in {src}")
    services = []
    for gi, grp in enumerate(groups):
        base = cfg["services"][gi] if gi < len(cfg["services"]) else {"id": f"svc-{gi + 1}", "number": gi + 1, "name": f"M14 {gi + 1}"}
        svc = {"id": base["id"], "number": base["number"], "name": names[gi] or base["name"], "programmes": []}
        for pi, f in enumerate(grp):
            if not f.exists():
                sys.exit(f"lineup file missing: {f}")
            j = probe(f)
            v = [s for s in j["streams"] if s["codec_type"] == "video"]
            if not v:
                sys.exit(f"{f.name}: no video stream")
            has_audio = any(s["codec_type"] == "audio" for s in j["streams"])
            dur = int(float(j["format"]["duration"]))  # whole seconds, so both variants end together
            if dur < 4:
                sys.exit(f"{f.name}: shorter than 4 s")
            title = re.sub(r"\s+", " ", f.stem.split("\uff5c")[0].split("|")[0]).strip()[:60]
            svc["programmes"].append({"assetId": f"{slug(base['id'])}-{pi + 1}-{slug(f.stem)[:12]}", "title": title,
                                      "durationSec": dur, "source": str(f.resolve()), "hasAudio": has_audio})
        if svc["programmes"]:
            services.append(svc)
    cfg["services"] = services


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--config", default="config/broadcast.json")
    ap.add_argument("--out", default="media")
    ap.add_argument("--scale", type=float, default=1.0)
    ap.add_argument("--source", help="IMPORT mode: folder with the user's video files")
    ap.add_argument("--lineup", help="IMPORT mode: lineup.json (default: DIR/lineup.json if present)")
    ap.add_argument("--test-markers", action="store_true", help="burn verification markers into the video")
    ap.add_argument("--jobs", type=int, default=4, help="parallel encodes")
    a = ap.parse_args()
    cfg = json.loads(Path(a.config).read_text())
    if a.source:
        import_lineup(cfg, a.source, a.lineup)
        a.scale = 1.0
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    manifest = {"schemaVersion": 1, "assets": []}
    failed = False
    jobs = []
    for svc in cfg["services"]:
        for pi, prog in enumerate(svc["programmes"]):
            dur = prog["durationSec"] if a.source else max(4, round(prog["durationSec"] * a.scale))
            prog["durationSec"] = dur
            for qn, q in cfg["variants"].items():
                jobs.append((svc, prog, qn, q, dur, pi))

    def work(j):
        svc, prog, qn, q, dur, pi = j
        print(f"encoding {prog['assetId']}_{qn} ({dur} s) ...", flush=True)
        p = generate(cfg, prog, qn, q, out, dur, pi, a.test_markers)
        errs, kf, d = verify(p, q, dur, cfg)
        idx = {"assetHash": sha256(p), "assetId": prog["assetId"], "quality": qn,
               "durationUs": round(d * 1e6), "entries": kf}
        (out / f"{prog['assetId']}_{qn}.index.json").write_text(json.dumps(idx))
        print(("FAIL " if errs else "ok   ") + p.name, errs or "", flush=True)
        return {"service": svc["id"], "assetId": prog["assetId"], "quality": qn, "file": p.name,
                "sha256": idx["assetHash"], "durationSec": dur, "keyframes": len(kf), "errors": errs}

    with ThreadPoolExecutor(max_workers=max(1, a.jobs)) as ex:
        manifest["assets"] = list(ex.map(work, jobs))
    failed = any(m["errors"] for m in manifest["assets"])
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
