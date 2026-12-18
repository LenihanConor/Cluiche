"""Unit tests for topic_coverage (pure logic, fakes only; no game, no editor)."""
import json

import pytest

import topic_coverage as tc

STAGE = "cluichetest/DummyStage"


def pub(*names):
    return [{"name": n, "mode": "stream", "count": 1, "lastPublishMs": 5} for n in names]


def gaps_for(*entries):
    return {(s, i, t): {"reason": "r", "owner": "o"} for (s, i, t) in entries}


def kinds(failures):
    return sorted(f.kind for f in failures)


def test_unlisted_missing_publisher_fails():
    f = tc.compute_coverage(STAGE, {"a_inspector": {"a.state": 3}}, pub(), {})
    assert kinds(f) == ["missing_publisher"]
    assert STAGE in f[0].message and "a_inspector" in f[0].message and "a.state" in f[0].message


def test_name_mismatch_lists_unsubscribed_published():
    f = tc.compute_coverage(STAGE, {"ai_inspector": {"ai_budget.state": 0}}, pub("ai.budget"), {})
    assert kinds(f) == ["missing_publisher"]
    assert "published names not subscribed: ['ai.budget']" in f[0].message


def test_listed_gap_passes():
    g = gaps_for((STAGE, "a_inspector", "a.state"))
    assert tc.compute_coverage(STAGE, {"a_inspector": {"a.state": 0}}, pub(), g) == []


def test_stale_gap_when_now_published_with_data():
    g = gaps_for((STAGE, "a_inspector", "a.state"))
    f = tc.compute_coverage(STAGE, {"a_inspector": {"a.state": 2}}, pub("a.state"), g)
    assert kinds(f) == ["stale_gap"]


def test_stale_gap_when_not_subscribed():
    g = gaps_for((STAGE, "a_inspector", "a.state"))
    f = tc.compute_coverage(STAGE, {"a_inspector": {}}, pub(), g)
    assert kinds(f) == ["stale_gap"]


def test_no_data_fails_then_listed_silent():
    sub = {"a_inspector": {"a.state": 0}}
    f = tc.compute_coverage(STAGE, sub, pub("a.state"), {})
    assert kinds(f) == ["no_data"]
    g = gaps_for((STAGE, "a_inspector", "a.state"))
    assert tc.compute_coverage(STAGE, sub, pub("a.state"), g) == []


def test_ai_old_names_fail_new_names_pass():
    sub = {"ai_inspector": {"ai_budget.state": 4, "utility_ai.state": 4, "rules.state": 4, "htn.state": 4}}
    f = tc.compute_coverage(STAGE, sub, pub("ai.budget", "ai.utility", "ai.rules", "ai.htn"), {})
    assert kinds(f) == ["missing_publisher"] * 4
    assert tc.compute_coverage(STAGE, sub, pub(*sub["ai_inspector"]), {}) == []


def test_other_stage_gaps_ignored():
    g = gaps_for(("cluichetest/Other", "a_inspector", "a.state"))
    assert tc.compute_coverage(STAGE, {"a_inspector": {"a.state": 1}}, pub("a.state"), g) == []


def test_format_failures_and_subscribed_from_get_state():
    f = tc.compute_coverage(STAGE, {"a_inspector": {"a.state": 0}}, pub(), {})
    assert "a.state" in tc.format_failures(f)
    state = {"connected": True, "topics": {"x.y": {"count": 7, "ageMs": 1, "payload": {}}}}
    assert tc.subscribed_from_get_state("p", state) == {"x.y": 7}
    assert tc.subscribed_from_get_state("p", {"connected": False}) == {}


def _write(tmp_path, entries):
    p = tmp_path / "gaps.json"
    p.write_text(json.dumps({"gaps": entries}), encoding="utf-8")
    return p


def entry(**over):
    e = {"stage": STAGE, "inspector": "i", "topic": "t", "reason": "why", "owner": "row"}
    e.update(over)
    return {k: v for k, v in e.items() if v is not None}


def test_load_gaps_ok_and_missing_file(tmp_path):
    g = tc.load_gaps(_write(tmp_path, [entry()]))
    assert (STAGE, "i", "t") in g
    assert tc.load_gaps(tmp_path / "nope.json") == {}


@pytest.mark.parametrize("bad", [entry(reason=None), entry(owner=""), entry(topic=None)])
def test_load_gaps_rejects_incomplete(tmp_path, bad):
    with pytest.raises(ValueError):
        tc.load_gaps(_write(tmp_path, [bad]))


def test_load_gaps_rejects_duplicate(tmp_path):
    with pytest.raises(ValueError):
        tc.load_gaps(_write(tmp_path, [entry(), entry()]))
