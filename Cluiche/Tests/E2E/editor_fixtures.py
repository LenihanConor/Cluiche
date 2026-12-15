"""Editor journey fixtures: copy a checked-in project into the run folder, and hash a tree for no_mutation."""
import hashlib
import shutil
from pathlib import Path

FIXTURES_DIR = Path(__file__).resolve().parent / "fixtures" / "editor"


def fixture_source(name):
    src = FIXTURES_DIR / name
    if not src.is_dir():
        raise FileNotFoundError(f"unknown editor fixture {name!r} (looked in {FIXTURES_DIR})")
    return src


def prepare_fixture(name, run_dir):
    """Copy fixture `name` to <run_dir>/fixtures/<name> (replacing any previous copy) and return that path."""
    dest = Path(run_dir) / "fixtures" / name
    if dest.exists():
        shutil.rmtree(dest)
    shutil.copytree(fixture_source(name), dest)
    return dest


def project_files(fixture_dir):
    """(.cluicheproj, .diagame) paths inside a prepared fixture folder."""
    d = Path(fixture_dir)
    return next(d.glob("*.cluicheproj")), next(d.glob("*.diagame"))


def snapshot_tree(path):
    """{relative posix path: sha256 hex} for every file under path (sorted). Compare two snapshots with ==."""
    root = Path(path)
    return {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(root.rglob("*")) if p.is_file()}
