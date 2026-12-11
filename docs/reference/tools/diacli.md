# DiaCLI Reference

DiaCLI is the Python-based development CLI for the Cluiche platform. It provides environment provisioning, build pipeline execution, test orchestration, and automated test-fix loops via local LLMs.

**Location:** `Dia/DiaCLI/`
**Entry point:** `python -m dia_cli` (from `Dia/DiaCLI/`)
**Python:** 3.11+ (managed via `.python-version` and `.venv/`)

---

## Quick Start

```bash
# From repo root, activate the venv:
Dia\DiaCLI\.venv\Scripts\activate

# From Dia/DiaCLI/:
python -m dia_cli --help
```

---

## Global Options

These flags apply to every command:

| Flag | Description |
|------|-------------|
| `--no-color` | Disable ANSI colour output |
| `--quiet` | Suppress terminal output (JSON log still written) |
| `--log-json PATH` | Override NDJSON log file path |

---

## Commands

### `dia env` -- Environment Management

Manages the Cluiche development environment: toolchain, SDK dependencies, git submodules, Docker, and AI context.

#### `dia env verify`

Read-only health check. Safe for CI.

```
dia env verify [OPTIONS]
```

| Flag | Description |
|------|-------------|
| `--toolchain` | Check toolchain only (VS2022, Python, Git, Node, Docker) |
| `--deps` | Check deps.json dependencies only |
| `--submodules` | Check git submodules only |
| `--docker` | Check Docker only |
| `--claude` | Check Claude context only |
| `--local-llm` | Check aider, ollama, and `qwen2.5-coder:14b` model |
| `--json` | Machine-readable JSON output |
| `--quiet` | Print only WARNs and FAILs |

Exit codes: 0 = pass, 1 = fail, 2 = warn only.

JSON output schema:
```json
{
  "result": "pass|warn|fail",
  "checks": [
    {
      "name": "git",
      "category": "toolchain|deps|submodules",
      "status": "pass|warn|fail",
      "detail": "version or status info",
      "fix": "suggested remediation"
    }
  ]
}
```

#### `dia env setup`

Provision a fresh developer machine. Runs toolchain install, deps restore, submodule init, and Claude context wiring.

```
dia env setup [OPTIONS]
```

| Flag | Description |
|------|-------------|
| `--toolchain` | Run toolchain install step only (requires admin) |
| `--deps` | Run deps restore step only |
| `--dep ID` | Restore a single named dependency |
| `--submodules` | Run submodule init step only |
| `--claude` | Run AI context wiring step only |
| `--local-llm` | Install aider via pip and add to PATH; print ollama install instructions |
| `--force` | Re-run all steps even if sentinels are present |
| `--fail-fast` | Abort on first step failure |
| `--quiet` | Suppress progress output |

#### `dia env deps`

Restore binary SDK dependencies defined in `deps.json` at the repo root.

```
dia env deps [OPTIONS]
```

| Flag | Description |
|------|-------------|
| `--dep ID` | Restore a single named dependency |
| `--force` | Re-download even if sentinel says up-to-date |
| `--quiet` | Suppress progress output |

Each dependency in `deps.json` has an `id`, `version`, `url`, `sha256`, and `unzip_to` field. Sentinels are written to `.diaenv/<id>/<version>.sentinel` to skip unnecessary re-downloads.

#### `dia env claude-setup`

Generate `.claude/settings.local.json` from the template and wire the memory symlink.

```
dia env claude-setup [--force]
```

#### `dia env docker`

Manage the Docker Windows Container build environment.

```
dia env docker image [--force]    # Build or pull the Docker image
dia env docker deps  [--force]    # Restore External/ deps inside the container
dia env docker paths [--force]    # Verify/configure PATH inside the container
```

---

### `dia pipeline` -- Build Pipeline

Runs the multi-stage build pipeline. Stages are defined in `pipeline.toml` at the repo root.

```
dia pipeline [OPTIONS]
```

| Flag | Description |
|------|-------------|
| `--config CONFIG` | `Debug`, `Release`, or `Both` (default from `pipeline.toml`) |
| `--target TARGET` | Build target name (default from `pipeline.toml`) |
| `--stage STAGES` | Comma-separated stages to run (default: all for target) |
| `--force` | Re-run stages even if sentinels say up-to-date |
| `--docker` | Run all stages inside Docker container |

**Valid stages:** `compile-code`, `build-assets`, `deploy`

**Examples:**
```bash
# Full pipeline for default target
dia pipeline

# Debug build of googletest target only
dia pipeline --config Debug --target googletest

# Run only compile-code, forcing protobuf rebuild
dia pipeline --stage compile-code --force

# Build both Debug and Release
dia pipeline --config Both
```

**Pipeline stages:**

| Stage | What it does |
|-------|-------------|
| `compile-code` | Build pre-requisites (protobuf, CEF wrapper) then C++ via MSBuild |
| `build-assets` | Build game assets (placeholder, exits 0) |
| `deploy` | Copy runtime files (DLLs, assets) to `$(OutDir)` |

---

### `dia test` -- Test Execution

Run the various Cluiche test suites.

#### `dia test cli`

Run the DiaCLI Python test suite (pytest).

```
dia test cli [OPTIONS]
```

| Flag | Description |
|------|-------------|
| `--filter PATTERN` | Run only tests matching PATTERN (`-k` flag) |
| `--parallel` | Run in parallel via pytest-xdist (`-n auto`) |
| `--coverage-out PATH` | Write coverage XML report |
| `--docker` | Run tests inside Docker container |

Integration tests (marked `@pytest.mark.integration`) are excluded by default. Run them explicitly with:
```bash
python -m pytest tests/ -m integration
```

#### `dia test googletest`

Run the GoogleTest C++ suites: one exe per layer (`DiaTests`, `DraoiTests`, `CoWTests`, `CluicheTests`), declared as `[targets.googletest.suites.*]` in `pipeline.toml`.

```
dia test googletest [OPTIONS]
```

| Flag | Description |
|------|-------------|
| `--filter PATTERN` | Pass to `--gtest_filter`. With no `--layer`, the pattern is routed to the suite(s) that own it from `Cluiche/out/GoogleTests/suite-index.json`, so only those exes are built and run (a `routed: <Suite> (index)` line says so) |
| `--layer LAYER` | Only the suites of these layers: `dia`, `draoi`, `cow`, `cluiche` (comma list or repeat). Also accepted by `dia run` and `dia launch`. Omit it to run every suite |
| `--config CONFIG` | `Debug` or `Release` (default: `Debug`) |
| `--verbose` | Enable `--gtest_print_time=1` |
| `--docker` | Run inside Docker container |

Each suite exe lives at `Cluiche/bin/<Suite>/<Config>/x64/<Suite>.exe`. Per-suite results are merged into one `Cluiche/out/GoogleTests/last_run.xml`; per-suite shard logs sit in `Cluiche/out/GoogleTests/<Suite>/`. Iterate with `--layer` or a `--filter`; run the whole thing once at close-out.

With `--shards N` (N > 1) each shard's output is echoed with an `[s<i>]` prefix and saved to `Cluiche/out/GoogleTests/shard_<i>.log`. A final `[dia] shard <i>: ...` summary lists each shard; a shard that crashes (non-zero exit, hex for NTSTATUS codes), times out, or writes no XML is reported as `DIED`/`TIMED OUT` with the last test that had no `OK`, and fails the run.
The compile stage prints a de-duplicated `file(line): error CODE: message` list when MSBuild fails.

#### `dia test ui`

Run the DiaApplicationEditor Vitest suite.

```
dia test ui [OPTIONS]
```

| Flag | Description |
|------|-------------|
| `--filter PATTERN` | Pass to vitest `-t` flag |
| `--watch` | Run in watch mode (`npm run test:watch`) |
| `--docker` | Run inside Docker container |

Requires `node_modules/` in `Dia/DiaApplicationEditor/UI/`. Exit code 2 if missing.

#### `dia test env-integration`

Agentic end-to-end validation loop: provisions environment, runs build pipeline, executes tests, and optionally auto-fixes environment failures using Claude.

```
dia test env-integration [OPTIONS]
```

| Flag | Description |
|------|-------------|
| `--skip-env` | Skip Stage 1 (assume container already provisioned) |
| `--max-auto-fixes N` | Max automatic fix attempts before prompting (default: 1) |
| `--no-fix` | Fail immediately on any error |
| `--docker` | Run all stages inside Docker container |
| `--inject-fault TYPE` | [test only] Inject a simulated fault |

**Stages:**
1. `dia env setup` -- Provision environment
2. `dia pipeline` -- Build all targets
3. `dia test cli` + `dia test googletest` -- Run test suites

Failures are classified as `env` (environment) or `logic` (code bug). Environment failures can be auto-fixed via the Anthropic API.

---

### `dia fix` -- Automated Test-Fix Loop

Runs an aider test-fix loop against any valid `dia run` target. Uses a local Ollama model by default — zero cloud API cost per iteration.

```
dia fix <target> [OPTIONS]
```

| Flag | Description |
|------|-------------|
| `--filter PATTERN` | Scope tests — passed to `dia run <target> --filter=PATTERN` |
| `--model MODEL` | Override LLM (default: `ollama/qwen2.5-coder:14b`) |
| `--config CONFIG` | Build configuration passed to `dia run` (default: `Debug`) |
| `--max-iterations N` | Cap the fix loop at N iterations (default: 10) |
| `--dry-run` | Print the aider command without executing it |

**How it works:**

1. Runs `dia run <target>` as the aider test command
2. Feeds failures to the LLM (Qwen locally, or any cloud model via `--model`)
3. LLM edits source files
4. Re-runs tests — repeats until passing or `--max-iterations` reached
5. Prints a summary line on completion

**Examples:**
```bash
# Fix googletest failures using local Qwen (default)
dia fix googletest

# Scope to a specific suite
dia fix googletest --filter="SomeModule*"

# Preview what would run without executing
dia fix googletest --dry-run

# Use a cloud model instead
dia fix googletest --model claude-sonnet-4-6

# Limit to 3 iterations
dia fix googletest --max-iterations 3
```

**Exit codes:** 0 = all tests pass, non-zero = failures remain or error.

**Prerequisites:** Requires `aider` and `ollama` on PATH, and `qwen2.5-coder:14b` pulled.
Check with `dia env verify --local-llm`. Install with `dia env setup --local-llm`.

**Known limitation:** `dia fix` is only as good as `dia run`'s ability to surface failures. Silent failures not propagated to the exit code will not be caught.

---

## Configuration Files

| File | Location | Purpose |
|------|----------|---------|
| `deps.json` | Repo root | Binary SDK dependency manifest |
| `pipeline.toml` | Repo root | Build pipeline stage and target definitions |
| `winget.json` | Repo root | Toolchain packages for `winget import` |
| `Directory.Build.targets` | Repo root | MSBuild auto-restore hook (calls `dia env deps`) |

---

## Log Output

All commands emit structured NDJSON events to `Cluiche/out/DiaCLI/logs/<system>/last-run.ndjson`.

Event types: `run_started`, `run_completed`, `run_failed`, `stage_started`, `stage_completed`, `stage_failed`, `log_line`.

Every event has a `ts` (ISO 8601 timestamp). Completed/failed events include `duration_ms`.

---

## Testing

The DiaCLI test suite lives in `Dia/DiaCLI/tests/`:

| File | What it tests | Count |
|------|--------------|-------|
| `test_dia_env.py` | DiaEnv system (deps, verify, setup, docker, local-llm) | ~136 |
| `test_dia_pipeline.py` | DiaPipeline (config, stages, runner) | ~30 |
| `test_dia_test_cli.py` | `dia test cli` runner | ~11 |
| `test_dia_test_googletest.py` | `dia test googletest` runner | ~14 |
| `test_dia_test_ui.py` | `dia test ui` runner | ~14 |
| `test_dia_test_env_integration.py` | Agentic env-integration loop | ~16 |
| `test_dia_output.py` | OutputContext and NDJSON logging | ~20 |
| `test_cli_fix_command.py` | `dia fix` handler, dry-run, iterations, summary, env checks | 26 |
| `test_integration.py` | Integration tests (real machine state) | 28 |

Run unit tests:
```bash
cd Dia/DiaCLI
.venv/Scripts/python -m pytest tests/ -m "not integration" -v
```

Run integration tests:
```bash
.venv/Scripts/python -m pytest tests/ -m integration -v
```

Run all:
```bash
.venv/Scripts/python -m pytest tests/ -v
```
