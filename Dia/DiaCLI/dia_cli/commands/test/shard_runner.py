"""Run GoogleTests in parallel shards, capture per-shard logs and report crashes."""
from __future__ import annotations

import re
import subprocess
import sys
import threading
import xml.etree.ElementTree as ET
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional

from dia_cli.utils.asan_runtime import with_asan_runtime_on_path

from .slow_suites import DEFAULT_GTEST_FILTER_ARG
from .xml_merger import merge_xml

SHARD_TIMEOUT_S = 300

_RAN = re.compile(r"\[=+\]\s+(\d+) tests? from \d+ test suites? ran")
_PASSED = re.compile(r"\[\s+PASSED\s+\]\s+(\d+) tests?")
_FAILED_COUNT = re.compile(r"\[\s+FAILED\s+\]\s+(\d+) tests?, listed below")
_RUN = re.compile(r"\[\s+RUN\s+\]\s+(\S+)")
_OK = re.compile(r"\[\s+OK\s+\]\s+(\S+)")
_FAILED = re.compile(r"\[\s+FAILED\s+\]\s+([\w./]+)")


@dataclass
class ShardResult:
    index: int
    exit_code: int
    timed_out: bool = False
    xml_ok: bool = True
    ran: Optional[int] = None
    passed: Optional[int] = None
    failed_tests: list = field(default_factory=list)
    last_running: Optional[str] = None

    @property
    def failed(self) -> bool:
        return self.exit_code != 0 or self.timed_out or not self.xml_ok


def format_exit_code(code: int) -> str:
    if code < 0 or code >= 0x80000000:
        return f"0x{code & 0xFFFFFFFF:08X}"
    return str(code)


def parse_shard_output(lines) -> dict:
    """Extract counts, failed tests and the test still running at the end of the output."""
    info = {"ran": None, "passed": None, "failed_tests": [], "last_running": None}
    running: Optional[str] = None
    for line in lines:
        m = _RUN.search(line)
        if m:
            running = m.group(1)
            continue
        m = _OK.search(line)
        if m:
            if running == m.group(1):
                running = None
            continue
        if _FAILED_COUNT.search(line):
            continue
        m = _FAILED.search(line)
        if m:
            name = m.group(1)
            if running == name:
                running = None
            if name not in info["failed_tests"]:
                info["failed_tests"].append(name)
            continue
        m = _RAN.search(line)
        if m:
            info["ran"] = int(m.group(1))
            continue
        m = _PASSED.search(line)
        if m:
            info["passed"] = int(m.group(1))
    info["last_running"] = running
    return info


def _xml_parses(path: Path) -> bool:
    if not path.exists():
        return False
    try:
        ET.parse(str(path))
    except ET.ParseError:
        return False
    return True


def summarize_shard(r: ShardResult) -> str:
    code = format_exit_code(r.exit_code)
    if r.timed_out:
        tail = f" - last running test: {r.last_running}" if r.last_running else ""
        return f"[dia] shard {r.index}: TIMED OUT after {SHARD_TIMEOUT_S}s{tail}"
    if r.exit_code != 0 and r.last_running:
        return (f"[dia] shard {r.index}: DIED exit {code} - last running test: "
                f"{r.last_running} (no OK)")
    if r.exit_code != 0 and r.ran is None:
        return f"[dia] shard {r.index}: DIED exit {code} - no test summary in output"
    ran = r.ran if r.ran is not None else 0
    passed = r.passed if r.passed is not None else 0
    line = f"[dia] shard {r.index}: {ran} ran, {passed} passed, {len(r.failed_tests)} failed (exit {code})"
    if r.failed_tests:
        line += " - failed: " + ", ".join(r.failed_tests)
    if r.exit_code == 0 and not r.xml_ok:
        line += " - XML result file missing or unparseable"
    return line


def summarize_all(results: list) -> list:
    lines = [summarize_shard(r) for r in sorted(results, key=lambda r: r.index)]
    ran = sum(r.ran or 0 for r in results)
    passed = sum(r.passed or 0 for r in results)
    failed = sum(len(r.failed_tests) for r in results)
    bad = sum(1 for r in results if r.failed)
    lines.append(f"[dia] total: {ran} ran, {passed} passed, {failed} failed, "
                 f"{bad}/{len(results)} shard(s) failed")
    return lines


_print_lock = threading.Lock()


def _run_shard(binary: Path, out_dir: Path, shard_index: int, total_shards: int,
               xml_path: Path, filter_pattern: Optional[str], run_all: bool, verbose: bool,
               config: str, log_path: Optional[Path] = None,
               cmd_prefix: Optional[list] = None,
               timeout_s: float = SHARD_TIMEOUT_S) -> ShardResult:
    """cmd_prefix replaces the binary in the command (test seam for a fake gtest binary)."""
    cmd = list(cmd_prefix) if cmd_prefix else [str(binary)]
    cmd.append(f"--gtest_output=xml:{xml_path}")
    if filter_pattern:
        cmd.append(f"--gtest_filter={filter_pattern}")
    elif not run_all:
        cmd.append(DEFAULT_GTEST_FILTER_ARG)
    if verbose:
        cmd.append("--gtest_print_time=1")
    env = with_asan_runtime_on_path(None, config)
    env["GTEST_TOTAL_SHARDS"] = str(total_shards)
    env["GTEST_SHARD_INDEX"] = str(shard_index)
    lines: list = []
    result = ShardResult(index=shard_index, exit_code=1)
    log_file = open(log_path, "w", encoding="utf-8", errors="replace") if log_path else None
    try:
        proc = subprocess.Popen(cmd, cwd=str(out_dir), env=env, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                                errors="replace", bufsize=1)

        def pump() -> None:
            for raw in proc.stdout:
                line = raw.rstrip("\r\n")
                lines.append(line)
                if log_file:
                    log_file.write(line + "\n")
                    log_file.flush()
                with _print_lock:
                    sys.stdout.write(f"[s{shard_index}] {line}\n")
                    sys.stdout.flush()

        reader = threading.Thread(target=pump, daemon=True)
        reader.start()
        try:
            result.exit_code = proc.wait(timeout=timeout_s)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
            result.exit_code = 1
            result.timed_out = True
        reader.join(timeout=10)
    finally:
        if log_file:
            log_file.close()
    info = parse_shard_output(lines)
    result.ran, result.passed = info["ran"], info["passed"]
    result.failed_tests, result.last_running = info["failed_tests"], info["last_running"]
    result.xml_ok = _xml_parses(xml_path)
    return result


def run_shards_detailed(
    binary: Path,
    out_dir: Path,
    repo_root: Path,
    num_shards: int,
    filter_pattern: Optional[str],
    run_all: bool,
    verbose: bool,
    config: str = "Debug",
    cmd_prefix: Optional[list] = None,
    out_base: Optional[Path] = None,
    timeout_s: float = SHARD_TIMEOUT_S,
) -> tuple:
    """Run shards and return (exit_code, [ShardResult]). `out_base` defaults to out/GoogleTests."""
    if out_base is None:
        out_base = repo_root / "Cluiche" / "out" / "GoogleTests"
    out_base.mkdir(parents=True, exist_ok=True)

    shard_xml_paths = [out_base / f"shard_{i}.xml" for i in range(num_shards)]
    for p in shard_xml_paths:
        p.unlink(missing_ok=True)  # a stale XML must not mask a crashed shard

    with ThreadPoolExecutor(max_workers=num_shards) as pool:
        futures = [
            pool.submit(_run_shard, binary, out_dir, i, num_shards, shard_xml_paths[i],
                        filter_pattern, run_all, verbose, config,
                        out_base / f"shard_{i}.log", cmd_prefix, timeout_s)
            for i in range(num_shards)
        ]
        results = [f.result() for f in futures]

    merge_xml(shard_xml_paths, out_base / "merged.xml")

    print()
    for line in summarize_all(results):
        print(line)
    return (1 if any(r.failed for r in results) else 0), results


def run_shards(
    binary: Path,
    out_dir: Path,
    repo_root: Path,
    num_shards: int,
    filter_pattern: Optional[str],
    run_all: bool,
    verbose: bool,
    config: str = "Debug",
    cmd_prefix: Optional[list] = None,
) -> int:
    code, _ = run_shards_detailed(binary, out_dir, repo_root, num_shards, filter_pattern,
                                  run_all, verbose, config, cmd_prefix)
    return code
