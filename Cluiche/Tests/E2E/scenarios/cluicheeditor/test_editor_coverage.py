"""journey-checks-and-evidence Task 7 (AC6, AC7): coverage check and stale judging. Tmp dirs and stubs only."""
import json
import sys
from pathlib import Path

E2E_DIR = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(E2E_DIR))

import editor_coverage  # noqa: E402


def _plugin_src(root, rel, type_name):
    p = root / "Dia" / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(f'REGISTER_EDITOR_PLUGIN({type_name}Class, "{type_name}")\n', encoding="utf-8")


def _journey(scen, name, plugin):
    scen.mkdir(parents=True, exist_ok=True)
    (scen / name).write_text(
        f'import pytest\npytestmark = pytest.mark.journey(plugin="{plugin}", checks=["x"])\n', encoding="utf-8")


def _setup(tmp_path):
    repo, scen = tmp_path / "repo", tmp_path / "scen"
    _plugin_src(repo, "A/APlugin.cpp", "DiaCoveredEditor")
    _plugin_src(repo, "B/BPlugin.cpp", "DiaOldGapInspector")
    _plugin_src(repo, "C/CPlugin.cpp", "DiaBrandNewPlugin")
    _journey(scen, "test_a.py", "coverededitor")
    gaps = tmp_path / "gaps.json"
    gaps.write_text(json.dumps({"known_gaps": [{"plugin": "DiaOldGapInspector", "reason": "pre-existing"}]}))
    return repo, scen, gaps


def test_ac6_missing_known_gap_and_covered(tmp_path):
    repo, scen, gaps = _setup(tmp_path)
    r = editor_coverage.check_coverage(repo_root=repo, scenarios_dir=scen, known_gaps_file=gaps)
    assert r["missing"] == ["DiaBrandNewPlugin"]
    assert r["known_gaps"] == ["DiaOldGapInspector"]
    assert r["covered"] == ["DiaCoveredEditor"]


def test_ac6_missing_recorded_in_run_json_and_cli_exit(tmp_path, capsys):
    repo, scen, gaps = _setup(tmp_path)
    ev = tmp_path / "ev"
    ev.mkdir()
    (ev / "run.json").write_text(json.dumps({"counts": {"passed": 2}}))
    editor_coverage.check_coverage(repo_root=repo, scenarios_dir=scen, known_gaps_file=gaps, evidence_dir=ev)
    run = json.loads((ev / "run.json").read_text())
    assert run["counts"]["missing"] == 1 and run["counts"]["passed"] == 2
    assert run["coverage"]["missing"] == ["DiaBrandNewPlugin"]


def test_ac6_no_missing_when_journey_added(tmp_path):
    repo, scen, gaps = _setup(tmp_path)
    _journey(scen, "test_new.py", "brandnew")
    r = editor_coverage.check_coverage(repo_root=repo, scenarios_dir=scen, known_gaps_file=gaps)
    assert r["missing"] == []


def test_real_repo_has_no_unlisted_missing_plugins():
    r = editor_coverage.check_coverage()
    assert r["missing"] == [], r["missing"]
    assert r["covered"], "real journeys must cover at least one real plug-in"


def _report(d, name, commit, status="passed"):
    (d / f"{name}.json").write_text(json.dumps(
        {"journey": name, "status": status, "revision": {"commit": commit, "diff_hash": "h"}}))


def test_ac7_stale_vs_head_and_own_status(tmp_path):
    _report(tmp_path, "old", "aaa111")
    _report(tmp_path, "same", "bbb222", status="failed")
    (tmp_path / "run.json").write_text("{}")
    r = editor_coverage.judge_dir(tmp_path, "bbb222")
    by = {j["journey"]: j["status"] for j in r["journeys"]}
    assert by == {"old": "stale", "same": "failed"}
    assert r["stale"] == ["old"]
    assert r["counts"] == {"stale": 1, "failed": 1}
