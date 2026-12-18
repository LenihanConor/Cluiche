"""dia clean out: pruning policy, in-use detection, failure handling, auto-prune."""
import os
import sys
import time

import pytest

from dia_cli.commands.clean import prune

DAY = 86400.0
NOW = 2_000_000_000.0


def _make(path, age_days, size=10, now=NOW, log=True):
    path.mkdir(parents=True)
    if log:
        (path / "log.jsonl").write_bytes(b"x" * size)
    t = now - age_days * DAY
    for p in list(path.iterdir()) + [path]:
        os.utime(p, (t, t))
    return path


def _session(out, app, n, age_days, now=NOW):
    return _make(out / app / "sessions" / f"20260101-{n:06d}-abcd{n:04d}", age_days, now=now)


@pytest.fixture
def out(tmp_path):
    d = tmp_path / "out"
    d.mkdir()
    return d


def _prune(out, apply=True, **kw):
    policy = kw.pop("policy", prune.Policy(keep=2, older_than_days=2))
    return prune.prune_out(out, policy, apply=apply, now=kw.pop("now", NOW), **kw)


def test_keeps_newest_n_and_deletes_older(out):
    dirs = [_session(out, "CluicheTest", i, age_days=10 + i) for i in range(5)]
    rep = _prune(out)
    assert [d.exists() for d in dirs] == [True, True, False, False, False]
    assert rep.deleted == 3 and rep.freed_bytes == 30


def test_keeps_anything_younger_than_older_than(out):
    old = [_session(out, "CluicheTest", i, age_days=30) for i in range(3)]
    fresh = [_session(out, "CluicheTest", 10 + i, age_days=0.5) for i in range(4)]
    _prune(out, policy=prune.Policy(keep=1, older_than_days=2))
    assert all(d.exists() for d in fresh)
    assert not any(d.exists() for d in old)


def test_keep_counts_per_collection(out):
    a = [_session(out, "A", i, age_days=10 + i) for i in range(3)]
    b = [_session(out, "B", i, age_days=10 + i) for i in range(3)]
    _prune(out)
    assert [d.exists() for d in a + b] == [True, True, False] * 2


def test_ignores_non_matching_names_and_loose_files(out):
    sess = out / "CluicheTest" / "sessions"
    keepers = [_make(sess / "latest", 99), _make(sess / "task0", 99)]
    (sess / "20260101-120000-x.txt").write_text("loose")
    loose = [out / "a.log", out / "b.png", out / "e2e_reports" / "e2e_20260101_120000.log"]
    loose[2].parent.mkdir(parents=True)
    for f in loose[:2]:
        f.write_text("x")
    loose[2].write_text("x")
    for p in keepers + loose + [sess / "20260101-120000-x.txt"]:
        os.utime(p, (NOW - 99 * DAY,) * 2)
    _prune(out, policy=prune.Policy(keep=0, older_than_days=0))
    assert all(p.exists() for p in keepers + loose + [sess / "20260101-120000-x.txt"])


def test_never_touches_protected_top_level_dirs(out):
    prot = [_make(out / n / "sessions" / "20260101-120000-abcd", 99) for n in ("scratch", "docs", "check")]
    rep = _prune(out, policy=prune.Policy(keep=0, older_than_days=0))
    assert all(p.exists() for p in prot)
    assert rep.deleted == 0


def test_e2e_run_folders_discovered_under_any_depth(out):
    runs = [_make(out / "e2e_reports" / "editor" / f"20260101_1200{i:02d}_00000", 20 + i) for i in range(4)]
    other = [_make(out / "e2e_reports" / "other" / f"20260101_1200{i:02d}", 20 + i) for i in range(3)]
    _prune(out)
    assert [d.exists() for d in runs] == [True, True, False, False]
    assert [d.exists() for d in other] == [True, True, False]


def test_include_filter(out):
    s = [_session(out, "CluicheTest", i, 10 + i) for i in range(4)]
    e = [_make(out / "e2e_reports" / "editor" / f"20260101_1200{i:02d}_00000", 20 + i) for i in range(4)]
    _prune(out, kinds=("e2e",))
    assert all(d.exists() for d in s)
    assert [d.exists() for d in e] == [True, True, False, False]


def test_dry_run_deletes_nothing_but_reports(out):
    dirs = [_session(out, "CluicheTest", i, 10 + i) for i in range(5)]
    rep = _prune(out, apply=False)
    assert all(d.exists() for d in dirs)
    assert rep.deleted == 3 and rep.freed_bytes == 30 and not rep.applied


def test_recent_activity_inside_folder_protects_it(out):
    d = _session(out, "CluicheTest", 1, age_days=30)
    _session(out, "CluicheTest", 2, age_days=29)
    _session(out, "CluicheTest", 3, age_days=28)
    # long-running session: old directory mtime, but log.jsonl written just now
    os.utime(d / "log.jsonl", (NOW - 60, NOW - 60))
    _prune(out, policy=prune.Policy(keep=0, older_than_days=2))
    assert d.exists()


@pytest.mark.skipif(sys.platform != "win32", reason="open handles block rename on Windows only")
def test_in_use_folder_skipped_and_counted(out):
    busy = _session(out, "CluicheTest", 1, 30)
    idle = _session(out, "CluicheTest", 2, 30)
    with open(busy / "log.jsonl", "ab"):
        rep = _prune(out, policy=prune.Policy(keep=0, older_than_days=2))
    assert busy.exists() and not idle.exists()
    assert rep.in_use == 1 and rep.deleted == 1


def test_failure_of_one_deletion_is_reported_not_raised(out):
    dirs = [_session(out, "CluicheTest", i, 10 + i) for i in range(4)]
    bad = dirs[2]

    def rm(p):
        if p == bad:
            raise OSError("boom")
        prune.default_rmtree(p)

    rep = _prune(out, rmtree=rm)
    assert bad.exists() and not dirs[3].exists()
    assert rep.deleted == 1 and len(rep.errors) == 1 and "boom" in rep.errors[0]


def test_read_only_files_are_deleted(out):
    d = _session(out, "CluicheTest", 1, 30)
    _session(out, "CluicheTest", 2, 5)
    ro = d / "log.jsonl"
    os.chmod(ro, 0o444)
    _prune(out, policy=prune.Policy(keep=1, older_than_days=2))
    assert not d.exists()


def test_refuses_path_outside_out_root(out, tmp_path):
    outside = _make(tmp_path / "elsewhere" / "20260101-120000-abcd", 99)
    coll = prune.Collection("x", "sessions", out / "x", [prune.Folder(outside, NOW - 99 * DAY, 1)])
    rep = prune.prune_collections(out, [coll], prune.Policy(keep=0, older_than_days=0), apply=True, now=NOW)
    assert outside.exists() and rep.deleted == 0 and rep.errors


def test_junction_or_symlink_not_followed(out, tmp_path):
    target = _make(tmp_path / "precious" / "20260101-120000-abcd", 99)
    link = out / "CluicheTest" / "sessions" / "20260101-120001-link"
    link.parent.mkdir(parents=True)
    try:
        os.symlink(target, link, target_is_directory=True)
    except OSError:
        import subprocess
        if sys.platform != "win32" or subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(target)],
                                                      capture_output=True).returncode != 0:
            pytest.skip("cannot create symlink or junction")
    _prune(out, policy=prune.Policy(keep=0, older_than_days=0))
    assert (target / "log.jsonl").exists()


def test_budget_stops_deleting(out):
    dirs = [_session(out, "CluicheTest", i, 10 + i) for i in range(6)]
    t = iter(range(0, 1000, 100))
    rep = _prune(out, budget_s=150, clock=lambda: next(t))
    assert rep.budget_exhausted and 0 < rep.deleted < 4


def test_auto_prune_respects_env(out, monkeypatch, capsys):
    dirs = [_session(out, "CluicheTest", i, 10 + i) for i in range(30)]
    monkeypatch.setenv("DIA_NO_AUTO_CLEAN", "1")
    assert prune.auto_prune(out, apps=["CluicheTest"], now=NOW) is None
    assert all(d.exists() for d in dirs)


def test_auto_prune_scoped_to_requested_collections(out, monkeypatch):
    monkeypatch.delenv("DIA_NO_AUTO_CLEAN", raising=False)
    mine = [_session(out, "CluicheTest", i, 10 + i) for i in range(30)]
    theirs = [_session(out, "CoW", i, 10 + i) for i in range(30)]
    runs = [_make(out / "e2e_reports" / "editor" / f"20260101_12{i:02d}00_00000", 20 + i) for i in range(30)]
    prune.auto_prune(out, apps=["cluichetest"], now=NOW)  # case-insensitive app match
    assert sum(d.exists() for d in mine) == 25
    assert all(d.exists() for d in theirs) and all(d.exists() for d in runs)
    prune.auto_prune(out, e2e=True, now=NOW)
    assert sum(d.exists() for d in runs) == 25


def test_auto_prune_never_raises(out, monkeypatch):
    monkeypatch.delenv("DIA_NO_AUTO_CLEAN", raising=False)

    def explode(*a, **k):
        raise RuntimeError("bad")

    monkeypatch.setattr(prune, "prune_collections", explode)
    assert prune.auto_prune(out, apps=["X"], now=NOW) is None


def test_auto_prune_one_line_only_over_100mb(out, monkeypatch):
    monkeypatch.delenv("DIA_NO_AUTO_CLEAN", raising=False)
    lines = []
    for i in range(27):
        _session(out, "CluicheTest", i, 10 + i)
    prune.auto_prune(out, apps=["CluicheTest"], now=NOW, echo=lines.append)
    assert lines == []
    big = [_make(out / "CoW" / "sessions" / f"20260101-1200{i:02d}-aa", 10 + i, size=1) for i in range(27)]
    monkeypatch.setattr(prune, "dir_size", lambda p: 60 * 1024 * 1024)
    prune.auto_prune(out, apps=["CoW"], now=NOW, echo=lines.append)
    assert len(lines) == 1 and "freed" in lines[0]


def test_auto_prune_ignores_folder_created_after_call_began(out, monkeypatch):
    monkeypatch.delenv("DIA_NO_AUTO_CLEAN", raising=False)
    old = [_session(out, "CluicheTest", i, 10 + i, now=time.time()) for i in range(27)]
    created = []
    real = prune.default_rmtree

    def rm(p):
        if not created:  # a new session appears while pruning runs
            created.append(_make(out / "CluicheTest" / "sessions" / "20260101-235959-new00000", 0, now=time.time()))
        real(p)

    monkeypatch.setattr(prune, "default_rmtree", rm)
    prune.auto_prune(out, apps=["CluicheTest"])
    assert created[0].exists()
    assert sum(d.exists() for d in old) == 25
