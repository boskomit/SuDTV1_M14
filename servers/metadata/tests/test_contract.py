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
CFG = Config.load(str(pathlib.Path(__file__).with_name("fixture.run.json")), "rtsp://10.0.2.2:8556")
EPOCH = 1_700_000_000_000
NOW = EPOCH + 5 * 3600 * 1000 + 777


def validator(name):
    schema = {"$ref": f"#/components/schemas/{name}", "components": OPENAPI["components"]}
    return jsonschema.Draft7Validator(schema)


def client(clock_ok=True, instance="inst-1", anchor=None):
    clock = (lambda: {"instance": instance, "epochUtcMs": EPOCH, "livePositionUs": (NOW - EPOCH) * 1000}) if clock_ok else (lambda: None)
    return TestClient(create_app(CFG, clock, lambda: NOW, anchor_fetch=anchor))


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
        assert s["variants"][0]["rtspUri"] == f"rtsp://10.0.2.2:8556/v1/play/{s['id']}/high"
    assert j["broadcastInstanceId"] == "inst-1" and j["epochUtcMs"] == EPOCH


def test_epg_matches_independent_oracle():
    svc = CFG.services[0]
    r = client().get(f"/v1/services/{svc['id']}/epg")
    assert r.status_code == 200
    j = r.json()
    validator("Epg").validate(j)
    assert j["coverageEndUtcMs"] - j["coverageStartUtcMs"] == 2 * DAY_MS
    # independent oracle: walk the timeline one programme at a time
    durs = [p["durationUs"] // 1000 for p in svc["programmes"]]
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


def test_config_rejects_duplicates_and_bad_values():
    import pytest
    def svc(i, n): return {"id": i, "number": n, "name": "X", "programmes": [{"assetId": "x", "title": "t", "durationUs": 1000000}]}
    base = {"schemaVersion": 1, "broadcastInstanceId": "i", "epochUtcMs": 1}
    with pytest.raises(ValueError):
        Config({**base, "services": [svc("a", 1), svc("b", 1)]}, "rtsp://x")           # duplicate number
    with pytest.raises(ValueError):
        Config({**base, "services": [svc("a", 1), svc("a", 2)]}, "rtsp://x")           # duplicate id
    with pytest.raises(ValueError):
        Config({**base, "epochUtcMs": 0, "services": [svc("a", 1)]}, "rtsp://x")       # invalid epoch
    bad = svc("a", 1); bad["programmes"][0]["durationUs"] = 0
    with pytest.raises(ValueError):
        Config({**base, "services": [bad]}, "rtsp://x")                                 # zero duration


def test_streaming_authority_must_match_shared_config():
    c = client(instance="other-instance")                       # clock of a different broadcast instance
    assert c.get("/v1/services").status_code == 503
    assert c.get("/v1/clock").status_code == 503


def test_anchor_projection_is_read_only_and_distinguishes_pending():
    body = {"instanceId": "inst-1", "requestId": "inst-1.t.1", "status": "ready"}
    ok = client(anchor=lambda rid: (200, body) if rid == "inst-1.t.1" else (404, None))
    assert ok.get("/v1/playback-anchors/inst-1.t.1").json() == body
    assert ok.get("/v1/playback-anchors/inst-1.t.9").status_code == 404
    assert client(anchor=lambda rid: None).get("/v1/playback-anchors/x").status_code == 503
    assert ok.post("/v1/playback-anchors/x").status_code == 405         # no control surface
