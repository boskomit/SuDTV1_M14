#!/usr/bin/env python3
"""Launcher step (TR-12): write ONE versioned run configuration shared by both production processes.
Contains broadcastInstanceId, epochUtcMs, services, ordered programmes with stable asset ids, titles,
durations in microseconds and the High/Low assets (path, sha256, index). Usage:
  make_run_config.py --media media --out run/broadcast.run.json [--instance ID] [--epoch-utc-ms MS]"""
import argparse, json, pathlib, time

ap = argparse.ArgumentParser()
ap.add_argument("--media", default="media")
ap.add_argument("--out", default="run/broadcast.run.json")
ap.add_argument("--instance")
ap.add_argument("--epoch-utc-ms", type=int)
a = ap.parse_args()
media = pathlib.Path(a.media).resolve()
tpl = json.loads((media / "broadcast.json").read_text())          # written by prepare_media.py (actual durations)
manifest = json.loads((media / "manifest.json").read_text())
by = {(m["assetId"], m["quality"]): m for m in manifest["assets"]}
now = int(time.time() * 1000)
cfg = {"schemaVersion": 1,
       "broadcastInstanceId": a.instance or f"inst-{now // 1000}",
       "epochUtcMs": a.epoch_utc_ms or now,
       "mediaDir": str(media),
       "mpegts": tpl["mpegts"], "services": []}
for s in tpl["services"]:
    svc = {"id": s["id"], "number": s["number"], "name": s["name"], "programmes": []}
    for p in s["programmes"]:
        assets = {}
        for q in ("high", "low"):
            m = by[(p["assetId"], q)]
            assets[q] = {"path": m["file"], "sha256": m["sha256"], "index": f"{p['assetId']}_{q}.index.json"}
        svc["programmes"].append({"assetId": p["assetId"], "title": p["title"], "durationUs": int(round(p["durationSec"] * 1_000_000)), "assets": assets})
    cfg["services"].append(svc)
out = pathlib.Path(a.out); out.parent.mkdir(parents=True, exist_ok=True)
out.write_text(json.dumps(cfg, indent=1))
print(out)
