"""OTT MW REST server (TR-14), Python/FastAPI profile.

Authoritative timeline comes from the streaming process' read-only clock
endpoint; if it is unavailable the server answers 503 rather than inventing
a timeline (design section 4).
"""
import hashlib
import json
import os
import time
from typing import Callable, Dict, Optional

import httpx
from fastapi import FastAPI
from fastapi.responses import JSONResponse

DAY_MS = 24 * 3600 * 1000


class Config:
    def __init__(self, raw: dict, rtsp_base: str):
        if raw.get("schemaVersion") != 1:
            raise ValueError("unsupported schemaVersion")
        self.services = raw["services"]
        ids, nums = set(), set()
        for s in self.services:
            if s["id"] in ids or s["number"] in nums or s["number"] < 1:
                raise ValueError("duplicate or invalid service id/number")
            ids.add(s["id"]); nums.add(s["number"])
            if not s["programmes"] or any(p["durationSec"] <= 0 for p in s["programmes"]):
                raise ValueError("invalid programmes")
        self.rtsp_base = rtsp_base.rstrip("/")
        self.revision = hashlib.sha256(json.dumps(
            [(s["id"], s["number"], s["name"]) for s in self.services], sort_keys=True).encode()).hexdigest()[:12]

    @staticmethod
    def load(path: str, rtsp_base: str) -> "Config":
        with open(path) as f:
            return Config(json.load(f), rtsp_base)

    def service(self, sid: str) -> Optional[dict]:
        return next((s for s in self.services if s["id"] == sid), None)


def http_clock(url: str) -> Callable[[], Optional[dict]]:
    def get() -> Optional[dict]:
        try:
            r = httpx.get(url, timeout=2.0)
            if r.status_code != 200:
                return None
            j = r.json()
            return j if {"instance", "epochUtcMs", "livePositionUs"} <= j.keys() else None
        except Exception:
            return None
    return get


def err(code: int, name: str, msg: str) -> JSONResponse:
    return JSONResponse(status_code=code, content={"code": name, "message": msg})


def schedule(service: dict, instance: str, epoch_ms: int, start_ms: int, end_ms: int):
    """Programmes of the cyclic playlist intersecting [start_ms, end_ms], t >= 0 only
    (pre-start entries are not configured; they would never imply history)."""
    durs = [int(round(p["durationSec"] * 1000)) for p in service["programmes"]]
    total = sum(durs)
    t0 = max(0, start_ms - epoch_ms)
    t1 = end_ms - epoch_ms
    out = []
    if t1 <= 0:
        return out
    cycle = t0 // total
    while cycle * total < t1:
        off = cycle * total
        for i, (p, d) in enumerate(zip(service["programmes"], durs)):
            s, e = off, off + d
            if e > t0 and s < t1:
                out.append({"occurrenceId": f"{instance}:{service['id']}:{cycle}:{i}", "title": p["title"],
                            "startUtcMs": epoch_ms + s, "endUtcMs": epoch_ms + e})
            off = e
        cycle += 1
    return out


def create_app(cfg: Config, clock: Callable[[], Optional[dict]], now_ms: Callable[[], int] = lambda: int(time.time() * 1000)) -> FastAPI:
    app = FastAPI(title="M14 metadata", version="1.0.0")

    @app.get("/v1/services")
    def services():
        c = clock()
        if c is None:
            return err(503, "clock_unavailable", "streaming authority unavailable")
        svcs = [{
            "id": s["id"], "number": s["number"], "name": s["name"],
            "variants": [{"id": q, "label": q.capitalize(), "rtspUri": f"{cfg.rtsp_base}/v1/play/{s['id']}/{q}"}
                         for q in ("high", "low")],
        } for s in sorted(cfg.services, key=lambda x: x["number"])]
        return {"schemaVersion": 1, "complete": True, "revision": cfg.revision,
                "broadcastInstanceId": c["instance"], "epochUtcMs": c["epochUtcMs"],
                "serverUtcMs": now_ms(), "services": svcs}

    @app.get("/v1/services/{sid}/epg")
    def epg(sid: str):
        s = cfg.service(sid)
        if s is None:
            return err(404, "unknown_service", "no such service")
        c = clock()
        if c is None:
            return err(503, "clock_unavailable", "streaming authority unavailable")
        now = now_ms()
        a, b = now - DAY_MS, now + DAY_MS
        return {"instance": c["instance"], "coverageStartUtcMs": a, "coverageEndUtcMs": b,
                "generatedAtUtcMs": now,
                "programmes": schedule(s, c["instance"], c["epochUtcMs"], a, b)}

    @app.get("/v1/clock")
    def clk():
        c = clock()
        if c is None:
            return err(503, "clock_unavailable", "streaming authority unavailable")
        return {"instance": c["instance"], "epochUtcMs": c["epochUtcMs"],
                "livePositionUs": c["livePositionUs"], "serverUtcMs": now_ms()}

    return app


def main():  # pragma: no cover
    import argparse
    import uvicorn
    ap = argparse.ArgumentParser()
    ap.add_argument("--config", default="config/broadcast.json")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--rtsp-base", default=os.environ.get("M14_RTSP_BASE", "rtsp://10.0.2.2:8554"))
    ap.add_argument("--clock-url", default="http://127.0.0.1:8081/v1/clock")
    a = ap.parse_args()
    uvicorn.run(create_app(Config.load(a.config, a.rtsp_base), http_clock(a.clock_url)), host=a.host, port=a.port)


if __name__ == "__main__":
    main()
