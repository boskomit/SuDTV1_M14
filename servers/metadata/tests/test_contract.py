import sys, pathlib; sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
"""TC-I01 (metadata part): schema + cross-record invariants + oracle schedule.
The oracle below recomputes the schedule with independent prefix arithmetic."""
import json
import pathlib

import jsonschema
from fastapi.testclient import TestClient

from m14meta.app import Config, create_app, DAY_MS

ROOT = pathlib.Path(__file__).resolve().parents[3]
OPENAPI = json.loads((ROOT / "specification/design/contracts/openapi.json").read_text())
CFG = Config.load(str(ROOT / "config/broadcast.json"), "rtsp://10.0.2.2:8554")
EPOCH = 1_700_000_000_000
NOW = EPOCH + 5 * 3600 * 1000 + 777


def validator(name):
    schema = {"$ref": f"#/components/schemas/{name}", "components": OPENAPI["components"]}
    return jsonschema.Draft7Validator(schema)


def client(clock_ok=True):
    clock = (lambda: {"instance": "inst-1", "epochUtcMs": EPOCH, "livePositionUs": (NOW - EPOCH) * 1000}) if clock_ok else (lambda: None)
    return TestClient(create_app(CFG, clock, lambda: NOW))


def test_catalogue_schema_and_invariants():
    r = client().get("/v1/services")
    assert r.status_code == 200
    j = r.json()
    validator("Catalogue").validate(j)
    nums = [s["number"] for s in j["services"]]
    assert nums == sorted(nums) and len(set(nums)) == len(nums)
    assert len({s["id"] for s in j["services"]}) == len(j["services"])
    for s in j["services"]:
        assert [v["id"] for v in s["variants"]] == ["high", "low"]
        assert s["variants"][0]["rtspUri"] == f"rtsp://10.0.2.2:8554/v1/play/{s['id']}/high"
    assert j["broadcastInstanceId"] == "inst-1" and j["epochUtcMs"] == EPOCH


def test_epg_matches_independent_oracle():
    svc = CFG.services[0]
    r = client().get(f"/v1/services/{svc['id']}/epg")
    assert r.status_code == 200
    j = r.json()
    validator("Epg").validate(j)
    assert j["coverageEndUtcMs"] - j["coverageStartUtcMs"] == 2 * DAY_MS
    # independent oracle: walk the timeline one programme at a time
    durs = [int(p["durationSec"] * 1000) for p in svc["programmes"]]
    expected, t, c = [], 0, 0
    while EPOCH + t < j["coverageEndUtcMs"]:
        for i, d in enumerate(durs):
            s, e = EPOCH + t, EPOCH + t + d
            if e > j["coverageStartUtcMs"] and s < j["coverageEndUtcMs"]:
                expected.append((f"inst-1:{svc['id']}:{c}:{i}", svc["programmes"][i]["title"], s, e))
            t += d
        c += 1
    got = [(p["occurrenceId"], p["title"], p["startUtcMs"], p["endUtcMs"]) for p in j["programmes"]]
    assert got == expected
    # contiguous, ordered, repeated occurrences distinguishable
    for a, b in zip(j["programmes"], j["programmes"][1:]):
        assert a["endUtcMs"] == b["startUtcMs"] and a["occurrenceId"] != b["occurrenceId"]


def test_errors_404_503():
    assert client().get("/v1/services/nope/epg").status_code == 404
    c = client(clock_ok=False)
    for path in ("/v1/services", f"/v1/services/{CFG.services[0]['id']}/epg", "/v1/clock"):
        r = c.get(path)
        assert r.status_code == 503
        validator("Error").validate(r.json())


def test_clock_schema():
    r = client().get("/v1/clock")
    validator("Clock").validate(r.json())
    assert r.json()["livePositionUs"] == (NOW - EPOCH) * 1000


def test_config_rejects_duplicates():
    import pytest
    bad = {"schemaVersion": 1, "services": [
        {"id": "a", "number": 1, "name": "A", "programmes": [{"assetId": "x", "title": "t", "durationSec": 1}]},
        {"id": "b", "number": 1, "name": "B", "programmes": [{"assetId": "y", "title": "t", "durationSec": 1}]}]}
    with pytest.raises(ValueError):
        Config(bad, "rtsp://x")
