"""Implementation for dia test googletest command."""
import copy
import subprocess
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Optional

from dia_cli.utils.repo_root import find_repo_root
from .slow_suites import DEFAULT_GTEST_FILTER_ARG, is_slow_suite

_DOCKER_IMAGE = "cluiche-build-env"
_BINARY_SUBPATH = "Cluiche/bin/GoogleTests/{config}/x64/GoogleTests.exe"
_PYTHON_DLL = "python311.dll"

_REPO_ROOT = find_repo_root(__file__)


def find_binary(repo_root: Path, config: str) -> Optional[Path]:
    p = repo_root / _BINARY_SUBPATH.format(config=config)
    return p if p.exists() else None


def _gtest_xml_output_path(repo_root: Path) -> Path:
    return repo_root / "Cluiche" / "out" / "GoogleTests" / "last_run.xml"


def _warn_untagged_slow_suites(xml_path: Path) -> None:
    if not xml_path.exists():
        return
    try:
        tree = ET.parse(str(xml_path))
    except ET.ParseError:
        return
    root = tree.getroot()
    violations = []
    for testsuite in root.iter("testsuite"):
        name = testsuite.get("name", "")
        time_str = testsuite.get("time", "0")
        try:
            elapsed = float(time_str)
        except ValueError:
            continue
        if elapsed > 0.5 and not is_slow_suite(name):
            violations.append((name, elapsed))
    if violations:
        print(f"WARNING: {len(violations)} suite(s) exceeded 500ms but are not tagged SLOW_:")
        for name, elapsed in violations:
            print(f"  {name} ({elapsed}s)  →  rename to SLOW_{name}")


def run(
    repo_root: Optional[Path],
    config: str,
    filter_pattern: Optional[str],
    verbose: bool,
    docker: bool,
    run_all: bool = False,
    shards: int = 0,
) -> int:
    root = repo_root if repo_root is not None else _REPO_ROOT

    if docker:
        return _run_docker(repo_root=root, config=config,
                           filter_pattern=filter_pattern, verbose=verbose,
                           shards=shards)

    binary = find_binary(root, config)
    if binary is None:
        binary_rel = _BINARY_SUBPATH.format(config=config)
        print(
            f"ERROR: GoogleTests.exe not found at {binary_rel}\n"
            f"Run: dia pipeline --stage compile-code --target googletest --config {config}"
        )
        return 2

    out_dir = binary.parent
    if not (out_dir / _PYTHON_DLL).exists():
        print(
            f"ERROR: Runtime dependencies not staged in {out_dir}\n"
            f"Run: dia pipeline --stage deploy --target googletest --config {config}"
        )
        return 2

    if shards > 1:
        from dia_cli.commands.test.shard_runner import run_shards
        return run_shards(
            binary=binary,
            out_dir=out_dir,
            repo_root=root,
            num_shards=shards,
            filter_pattern=filter_pattern,
            run_all=run_all,
            verbose=verbose,
            config=config,
        )

    out_xml = _gtest_xml_output_path(root)
    out_xml.parent.mkdir(parents=True, exist_ok=True)

    cmd = [str(binary)]
    if filter_pattern:
        cmd.append(f"--gtest_filter={filter_pattern}")
    elif not run_all:
        cmd.append(DEFAULT_GTEST_FILTER_ARG)
    if verbose:
        cmd.append("--gtest_print_time=1")
    cmd.append(f"--gtest_output=xml:{out_xml}")

    try:
        from dia_cli.utils.asan_runtime import with_asan_runtime_on_path
        result = subprocess.run(cmd, cwd=str(out_dir), timeout=300,
                                env=with_asan_runtime_on_path(None, config))
        _warn_untagged_slow_suites(out_xml)
        return result.returncode
    except subprocess.TimeoutExpired:
        print("ERROR: GoogleTests timed out after 300s — use --filter to isolate the hanging suite")
        return 1
    except FileNotFoundError as e:
        print(f"ERROR: command not found: {e}")
        return 1


def _run_docker(repo_root: Path, config: str, filter_pattern: Optional[str], verbose: bool,
                shards: int = 0) -> int:
    check = subprocess.run(
        ["docker", "image", "inspect", _DOCKER_IMAGE],
        capture_output=True,
    )
    if check.returncode != 0:
        print(
            f"ERROR: Docker image '{_DOCKER_IMAGE}' not found.\n"
            "Build it first with: dia env docker-build"
        )
        return 3

    forwarded = ["test", "googletest", "--config", config]
    if filter_pattern:
        forwarded += ["--filter", filter_pattern]
    if verbose:
        forwarded.append("--verbose")
    if shards > 1:
        forwarded += ["--shards", str(shards)]

    cmd = [
        "docker", "run", "--rm",
        "--volume", f"{repo_root}:C:/repo",
        "--workdir", "C:/repo",
        _DOCKER_IMAGE,
        "python", "-m", "dia_cli",
    ] + forwarded

    result = subprocess.run(cmd)
    return result.returncode


# ---------------------------------------------------------------------------
# Multi-suite runner (DiaTestSuites Feature 1)
# ---------------------------------------------------------------------------

@dataclass
class SuiteResult:
    name: str
    exit_code: int = 0
    tests_run: int = 0
    failures: list = field(default_factory=list)
    crashed: bool = False
    timed_out: bool = False
    error: str = ""
    result_xml: Optional[Path] = None

    @property
    def bad(self) -> bool:
        return bool(self.error) or self.crashed or self.timed_out or self.exit_code != 0


def _results_base(repo_root: Path) -> Path:
    return repo_root / "Cluiche" / "out" / "GoogleTests"


def _read_xml(xml_path: Optional[Path]):
    if xml_path is None or not xml_path.exists():
        return None
    try:
        return ET.parse(str(xml_path)).getroot()
    except ET.ParseError:
        return None


def _tests_run(root) -> int:
    total = 0
    for ts in root.iter("testsuite"):
        total += int(ts.get("tests", 0)) - int(ts.get("disabled", 0))
    return max(total, 0)


def _failed_tests(root) -> list:
    failed = []
    for ts in root.iter("testsuite"):
        for tc in ts.iter("testcase"):
            if tc.find("failure") is not None or tc.find("error") is not None:
                failed.append(f"{tc.get('classname') or ts.get('name', '')}.{tc.get('name', '')}")
    return failed


def _crash_exit(code: int) -> bool:
    return code not in (0, 1)


def _run_one_suite(repo_root, suite, config, filter_pattern, verbose, run_all, shards,
                   timeout_s, launcher, implicit) -> SuiteResult:
    res = SuiteResult(name=suite.name)
    exe_path = repo_root / suite.exe.format(config=config)
    layer_hint = suite.layers[0] if suite.layers else "<layer>"
    if not exe_path.exists():
        res.error = (f"{suite.exe.format(config=config)} not found. "
                     f"Build it with: dia run googletest --layer {layer_hint} --config {config}")
        res.exit_code = 2
        return res
    out_dir = exe_path.parent
    if not (out_dir / _PYTHON_DLL).exists():
        res.error = (f"runtime dependencies not staged in {out_dir}. "
                     f"Run: dia pipeline --stage deploy --target googletest --config {config}")
        res.exit_code = 2
        return res

    suite_out = _results_base(repo_root) if implicit else _results_base(repo_root) / suite.name
    suite_out.mkdir(parents=True, exist_ok=True)
    prefix = launcher(exe_path) if launcher else None

    if shards > 1:
        from dia_cli.commands.test.shard_runner import run_shards_detailed
        code, shard_results = run_shards_detailed(
            binary=exe_path, out_dir=out_dir, repo_root=repo_root, num_shards=shards,
            filter_pattern=filter_pattern, run_all=run_all, verbose=verbose, config=config,
            cmd_prefix=prefix, out_base=suite_out, timeout_s=timeout_s)
        res.result_xml = suite_out / "merged.xml"
        res.timed_out = any(r.timed_out for r in shard_results)
        res.crashed = any((not r.timed_out) and (_crash_exit(r.exit_code) or not r.xml_ok)
                          for r in shard_results)
        res.exit_code = code
    else:
        res.result_xml = suite_out / "last_run.xml"
        res.result_xml.unlink(missing_ok=True)  # a stale XML must not mask a crash
        cmd = list(prefix) if prefix else [str(exe_path)]
        if filter_pattern:
            cmd.append(f"--gtest_filter={filter_pattern}")
        elif not run_all:
            cmd.append(DEFAULT_GTEST_FILTER_ARG)
        if verbose:
            cmd.append("--gtest_print_time=1")
        cmd.append(f"--gtest_output=xml:{res.result_xml}")
        try:
            from dia_cli.utils.asan_runtime import with_asan_runtime_on_path
            proc = subprocess.run(cmd, cwd=str(out_dir), timeout=timeout_s,
                                  env=with_asan_runtime_on_path(None, config))
            res.exit_code = proc.returncode
            if not implicit:
                res.crashed = _crash_exit(proc.returncode) or (
                    proc.returncode == 0 and not res.result_xml.exists())
        except subprocess.TimeoutExpired:
            res.timed_out = True
            res.exit_code = 1
        except FileNotFoundError as e:
            res.error = f"command not found: {e}"
            res.exit_code = 1
            return res

    root = _read_xml(res.result_xml)
    if root is not None:
        res.tests_run = _tests_run(root)
        res.failures = _failed_tests(root)
    if (res.crashed or res.timed_out or res.failures) and res.exit_code == 0:
        res.exit_code = 1
    return res


def merge_results(results: list, out_path: Path) -> None:
    """Merge each suite's result XML into one <testsuites>, tagging every <testsuite> with exe=."""
    merged = ET.Element("testsuites")
    totals = {"tests": 0, "failures": 0, "errors": 0, "disabled": 0}
    time_total = 0.0
    for r in results:
        root = _read_xml(r.result_xml)
        if root is None:
            continue
        children = list(root.iter("testsuite"))
        for key in totals:
            if root.get(key) is not None:
                totals[key] += int(root.get(key))
            else:
                totals[key] += sum(int(c.get(key, 0)) for c in children)
        if root.get("time") is not None:
            time_total += float(root.get("time"))
        else:
            time_total += sum(float(c.get("time", 0)) for c in children)
        for child in children:
            node = copy.deepcopy(child)
            node.set("exe", r.name)
            merged.append(node)
    for key, value in totals.items():
        merged.set(key, str(value))
    merged.set("time", f"{time_total:g}")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    ET.ElementTree(merged).write(str(out_path), xml_declaration=True, encoding="utf-8")


def _suite_status_line(r: SuiteResult) -> str:
    if r.error:
        return f"[dia] {r.name}: ERROR - {r.error}"
    if r.timed_out:
        return f"[dia] {r.name}: TIMED OUT - use --filter to isolate the hanging suite"
    if r.crashed:
        return f"[dia] {r.name}: CRASHED (exit {r.exit_code}) - no usable result file"
    if r.exit_code != 0:
        return f"[dia] {r.name}: FAILED ({len(r.failures)} failing, {r.tests_run} ran)"
    if r.tests_run == 0:
        return f"[dia] {r.name}: skipped (no matching tests)"
    return f"[dia] {r.name}: PASSED ({r.tests_run} tests)"


def run_suites(
    repo_root: Optional[Path],
    suites: list,
    config: str,
    filter_pattern: Optional[str] = None,
    verbose: bool = False,
    run_all: bool = False,
    shards: int = 0,
    timeout_s: float = 300,
    launcher: Optional[Callable[[Path], list]] = None,
    implicit: bool = False,
) -> int:
    """Build-free runner loop: run each suite's exe in order and report one combined result.

    `implicit` is the legacy single-exe form (no suites table): results stay directly in
    out/GoogleTests/ and the process exit code is returned unchanged."""
    root = repo_root if repo_root is not None else _REPO_ROOT
    results = [_run_one_suite(root, s, config, filter_pattern, verbose, run_all, shards,
                              timeout_s, launcher, implicit) for s in suites]
    if implicit:
        return results[0].exit_code

    merge_results(results, _results_base(root) / "last_run.xml")
    print()
    for r in results:
        print(_suite_status_line(r))
    for r in results:
        for name in r.failures:
            print(f"  {r.name}: {name}")

    total = sum(r.tests_run for r in results)
    if any(r.bad for r in results):
        print(f"[dia] googletest: FAILED ({sum(1 for r in results if r.bad)}/{len(results)} suite(s) failed)")
        return 1
    if total == 0 and filter_pattern:
        print("[dia] googletest: FAILED - filter matched no tests in any selected suite")
        return 1
    print(f"[dia] googletest: PASSED ({total} tests across {len(results)} suite(s))")
    return 0
