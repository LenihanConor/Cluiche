"""dia launch <target> — execute an already-built target without rebuilding."""
import subprocess
import sys
import click
from dia_cli.utils.session_lock import with_session_lock
from pathlib import Path

from dia_cli.utils.repo_root import find_repo_root
from dia_cli.commands.pipeline.pipeline_config import (
    PipelineConfigError,
    launchable_targets,
    load_pipeline_config,
    resolve_target_exe,
)


_CONFIG_ALIASES = {"Asan": "Debug-Asan", "Ubsan": "Debug-Ubsan"}

# Exit code launch_target returns when `timeout` elapsed and the process tree was terminated (same value as timeout(1)).
TIMEOUT_EXIT_CODE = 124

# Targets whose Main understands `--automation` (CluicheTest parses it; CoW's Main does not).
AUTOMATION_TARGETS = frozenset({"cluichetest", "cluicheeditor"})

# Targets whose Main accepts --gateway-port / --devtools-port / --cef-cache / --ready-file (only meaningful with --automation).
PORT_OPTION_TARGETS = frozenset({"cluicheeditor"})


def supports_automation(target: str) -> bool:
    return target in AUTOMATION_TARGETS


def automation_args(target: str, automation: bool, gateway_port: int | None = None,
                    devtools_port: int | None = None, cef_cache: str | None = None,
                    ready_file: str | None = None) -> list[str]:
    """Exe args for the automation-mode options. Pure; raises click.UsageError/BadParameter on misuse."""
    given = [(flag, value) for flag, value in (("--gateway-port", gateway_port),
                                               ("--devtools-port", devtools_port),
                                               ("--cef-cache", cef_cache),
                                               ("--ready-file", ready_file)) if value is not None]
    for flag, value in given:
        if target not in PORT_OPTION_TARGETS:
            raise click.UsageError(f"option {flag} not supported for this target ('{target}')")
        if not automation:
            raise click.UsageError(f"option {flag} requires --automation")
        if flag in ("--gateway-port", "--devtools-port") and not (1 <= value <= 65535):
            raise click.BadParameter(f"{flag} must be in 1..65535, got {value}")
    args: list[str] = []
    if supports_automation(target) and automation:
        args.append("--automation")
    for flag, value in given:
        args.append(f"{flag}={value}")
    return args


def project_args(target: str, project: str | None, cluicheproj: str | None) -> list[str]:
    """Exe args that make CluicheEditor open a project: --project=<.diagame> and the bare <.cluicheproj>. Pure."""
    if project is None and cluicheproj is None:
        return []
    if target not in PORT_OPTION_TARGETS:
        flag = "--project" if project is not None else "--cluicheproj"
        raise click.UsageError(f"option {flag} not supported for this target ('{target}')")
    args: list[str] = []
    if project is not None:
        args.append(f"--project={project}")
    if cluicheproj is not None:
        args.append(cluicheproj)
    return args


def perf_args(perf: str | None) -> list[str]:
    """Translate the --perf option value into game args: None -> [], "" -> ["--perf"], "30" -> ["--perf=30"]."""
    if perf is None:
        return []
    if perf == "":
        return ["--perf"]
    if not perf.isdigit() or int(perf) <= 0:
        raise click.BadParameter(f"--perf expects a positive whole number of seconds, got '{perf}'")
    return [f"--perf={int(perf)}"]


LAYER_OPTION_HELP = ("For googletest: only these test layers (dia, draoi, cow, cluiche); "
                     "comma list or repeat the flag. Default: every layer.")


def layer_option(fn):
    """Shared `--layer` option for commands that build or run the googletest suites."""
    return click.option("--layer", "layers", multiple=True, metavar="LAYER", help=LAYER_OPTION_HELP)(fn)


def parse_layers(values) -> "set[str] | None":
    """`--layer` values -> layer set (None = all). A bad value is a usage error (exit 2)."""
    from dia_cli.commands.pipeline.pipeline_config import expand_layers
    try:
        return expand_layers(values)
    except PipelineConfigError as e:
        raise click.UsageError(str(e))


PERF_OPTION_HELP = ("Forward --perf to the game (profiling + perf-summary.json). "
                    "Use --perf=SECONDS to also exit the app after that many seconds.")


def _terminate_tree(proc: "subprocess.Popen") -> None:
    """Terminate `proc` and every descendant (taskkill /T on Windows, process-group kill elsewhere)."""
    import os
    if sys.platform == "win32":
        subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    else:
        try:
            import signal
            os.killpg(os.getpgid(proc.pid), signal.SIGKILL)
        except OSError:
            proc.kill()
    try:
        proc.wait(timeout=30)
    except subprocess.TimeoutExpired:
        proc.kill()


@click.command()
@click.argument("target")
@click.option("--config", default="Debug", metavar="CONFIG",
              help="Build configuration: Debug, Release, Asan, or Ubsan (default: Debug).")
@click.option("--filter", "filter_pattern", default=None, metavar="PATTERN",
              help="For googletest: pass --gtest_filter=PATTERN.")
@click.option("--verbose", is_flag=True, default=False,
              help="For googletest: show verbose output.")
@click.option("--all", "run_all", is_flag=True, default=False,
              help="For googletest: include SLOW_* suites (default excludes them).")
@click.option("--shards", default=0, metavar="N", type=int,
              help="For googletest: run in N parallel shards (0=disabled, omit for cpu_count-1).")
@layer_option
@click.option("--automation", "automation", is_flag=True, default=False,
              help="For cluichetest: enable timed auto-exit after each stage resolves (used by E2E runner). "
                   "For cluicheeditor: launch in automation mode (enables --gateway-port/--devtools-port/--cef-cache).")
@click.option("--gateway-port", "gateway_port", type=int, default=None, metavar="N",
              help="cluicheeditor with --automation: editor gateway port (1..65535).")
@click.option("--devtools-port", "devtools_port", type=int, default=None, metavar="N",
              help="cluicheeditor with --automation: CEF devtools port (1..65535).")
@click.option("--cef-cache", "cef_cache", type=str, default=None, metavar="DIR",
              help="cluicheeditor with --automation: CEF cache directory.")
@click.option("--ready-file", "ready_file", type=str, default=None, metavar="PATH",
              help="cluicheeditor with --automation: also write the DIA_READY / DIA_FAILED line to this file "
                   "(the editor is a GUI exe, so its stdout does not reach this terminal).")
@click.option("--project", "project", type=str, default=None, metavar="PATH",
              help="cluicheeditor: open this .diagame project at start-up (absolute path).")
@click.option("--cluicheproj", "cluicheproj", type=str, default=None, metavar="PATH",
              help="cluicheeditor: use this .cluicheproj as the editor project file (absolute path).")
@click.option("--source", "source", default=None, metavar="PATH",
              help="Absolute path passed as --dev-alias source=PATH (default: Cluiche/Assets/<app>).")
@click.option("--perf", "perf", is_flag=False, flag_value="", default=None, metavar="[SECONDS]",
              help=PERF_OPTION_HELP)
@click.option("--stage", "stage", default=None, metavar="NAME",
              help="Launch this stage from Boot (validated against the game's stage catalogue).")
@click.option("--preset", "preset", default=None, metavar="NAME",
              help="With --stage: launch preset declared by that stage.")
@click.pass_context
@with_session_lock("dia launch")
def cli(ctx, target, config, filter_pattern, verbose, run_all, shards, layers, automation, gateway_port, devtools_port, cef_cache, ready_file, project, cluicheproj, source, perf, stage, preset):
    """Launch an already-built target executable.

    TARGET is any launchable target in pipeline.toml (one with `exe` or `app_name`).

    This does NOT build — use 'dia run <target>' to pipeline + launch.
    """
    layer_set = parse_layers(layers)
    auto_clean_for_target(find_repo_root(__file__), target)
    exit_code = launch_target(
        target=target,
        config=config,
        filter_pattern=filter_pattern,
        verbose=verbose,
        run_all=run_all,
        shards=shards,
        automation=automation,
        source_override=source,
        extra_args=perf_args(perf),
        stage=stage,
        preset=preset,
        layers=layer_set,
        gateway_port=gateway_port,
        devtools_port=devtools_port,
        cef_cache=cef_cache,
        ready_file=ready_file,
        project=project,
        cluicheproj=cluicheproj,
    )
    ctx.exit(exit_code)


def auto_clean_for_target(repo_root: Path, target: str, e2e: bool = False) -> None:
    """Quiet start-of-command prune of old run folders this target produces. Never raises; DIA_NO_AUTO_CLEAN=1 disables."""
    try:
        from dia_cli.commands.clean import prune
        names = {target}
        try:
            t = load_pipeline_config(repo_root).targets.get(target)
            if t is not None and t.app_name:
                names.add(t.app_name)
        except PipelineConfigError:
            pass
        prune.auto_prune(repo_root / "Cluiche" / "out", apps=sorted(names), e2e=e2e, echo=click.echo)
    except Exception:  # noqa: BLE001 - housekeeping must never break a run
        pass


def check_launch_selection(repo_root: Path, pipeline_config, target: str,
                           stage: str | None, preset: str | None) -> str | None:
    """Error message for a bad --stage/--preset on `target`, or None. Shared by dia launch and dia run."""
    if not stage and not preset:
        return None
    from dia_cli.utils.launch_selection import validate_launch_selection
    t = pipeline_config.targets.get(target)
    app_name = t.app_name if (t is not None and t.launchable and not t.exe) else None
    return validate_launch_selection(repo_root, app_name, stage, preset)


def _resolve_dev_aliases(target: str, repo_root: Path) -> list[str]:
    """Return ['--dev-alias', 'source=<abs>'] for app targets whose asset dir exists, else []."""
    try:
        t = load_pipeline_config(repo_root).targets.get(target)
    except PipelineConfigError:
        return []
    # app_name defaults to the target name in TargetConfig, so only targets that
    # derive their exe from app_name (launchable, no explicit exe) count as apps.
    if t is None or not t.launchable or t.exe or not t.app_name:
        return []
    source = repo_root / "Cluiche" / "Assets" / t.app_name
    if not source.is_dir():
        return []
    return ["--dev-alias", f"source={source}"]


def launch_target(target: str, config: str, filter_pattern: str = None,
                  verbose: bool = False, run_all: bool = False, shards: int = 0,
                  automation: bool = False, source_override: str | None = None,
                  extra_args: list[str] | None = None, timeout: float | None = None,
                  stage: str | None = None, preset: str | None = None,
                  layers: "set[str] | None" = None,
                  suite_names: "list[str] | None" = None,
                  gateway_port: int | None = None, devtools_port: int | None = None,
                  cef_cache: str | None = None, ready_file: str | None = None,
                  project: str | None = None, cluicheproj: str | None = None) -> int:
    config = _CONFIG_ALIASES.get(config, config)
    repo_root = find_repo_root(__file__)

    try:
        pipeline_config = load_pipeline_config(repo_root)
    except PipelineConfigError as e:
        click.echo(f"ERROR: {e}", err=True)
        return 2

    exe_template = None
    if target in pipeline_config.targets:
        exe_template = resolve_target_exe(pipeline_config.targets[target])
    if exe_template is None:
        known = ", ".join(sorted(launchable_targets(pipeline_config)))
        click.echo(f"ERROR: unknown target '{target}' (known: {known})", err=True)
        return 2

    try:
        automation_cmd_args = automation_args(target, automation, gateway_port, devtools_port, cef_cache, ready_file)
        automation_cmd_args += project_args(target, project, cluicheproj)
    except click.ClickException as e:
        click.echo(f"ERROR: {e.format_message()}", err=True)
        return 2

    error = check_launch_selection(repo_root, pipeline_config, target, stage, preset)
    if error:
        click.echo(f"ERROR: {error}", err=True)
        return 2

    if source_override is not None:
        src = Path(source_override)
        if not src.is_absolute() or not src.is_dir():
            click.echo(f"ERROR: --source must be an existing absolute directory: {source_override}",
                       err=True)
            return 2

    target_cfg = pipeline_config.targets[target]
    if target_cfg.suites or target == "googletest":
        # Test target: run the selected suite exes (the legacy single-exe form is one implicit suite).
        try:
            target_cfg = pipeline_config.select_layers(target, layers).targets[target]
        except PipelineConfigError as e:
            click.echo(f"ERROR: {e}", err=True)
            return 2
        suites = target_cfg.effective_suites()
        refresh = False
        if suite_names is not None:                     # already routed by the caller (dia run)
            suites = [s for s in suites if s.name in suite_names]
        elif filter_pattern and layers is None and target_cfg.suites:
            from dia_cli.commands.test.suite_router import route_and_report
            suites, refresh = route_and_report(repo_root, suites, config, filter_pattern, click.echo)
        from dia_cli.commands.test.googletest_runner import run_suites
        exit_code = run_suites(
            repo_root, suites, config,
            filter_pattern=filter_pattern, verbose=verbose, run_all=run_all, shards=shards,
            timeout_s=timeout, implicit=not target_cfg.suites, check_runtime=False,
        )
        if refresh:
            from dia_cli.commands.test import suite_index
            suite_index.refresh_index(repo_root, suites, config)
        return exit_code
    if layers is not None:
        click.echo(f"ERROR: --layer only applies to targets with test suites; '{target}' has none", err=True)
        return 2

    exe_rel = exe_template.format(config=config)
    exe_path = repo_root / exe_rel
    if not exe_path.exists():
        click.echo(
            f"ERROR: {exe_rel} not found.\n"
            f"Build it first with: dia run {target} --config {config}",
            err=True,
        )
        return 2

    cmd = [str(exe_path)]
    if source_override is not None:
        if _resolve_dev_aliases(target, repo_root):
            cmd += ["--dev-alias", f"source={source_override}"]
    else:
        cmd += _resolve_dev_aliases(target, repo_root)
    cmd += automation_cmd_args
    if extra_args:
        cmd += list(extra_args)
    if stage:
        cmd += ["--stage", stage]
        if preset:
            cmd += ["--preset", preset]
    out_dir = exe_path.parent
    try:
        from dia_cli.utils.asan_runtime import with_asan_runtime_on_path
        env = with_asan_runtime_on_path(None, config)
        if timeout is None:
            result = subprocess.run(cmd, cwd=str(out_dir), env=env)
        else:
            popen_kw = {} if sys.platform == "win32" else {"start_new_session": True}
            proc = subprocess.Popen(cmd, cwd=str(out_dir), env=env, **popen_kw)
            try:
                code = proc.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                _terminate_tree(proc)
                click.echo(f"[dia] {target}: TIMED OUT after {timeout:g}s (process tree terminated)", err=True)
                return TIMEOUT_EXIT_CODE
            result = subprocess.CompletedProcess(cmd, code)
        if result.returncode == 0:
            click.echo(f"[dia] {target}: PASSED (exit 0)")
        else:
            click.echo(f"[dia] {target}: FAILED (exit {result.returncode})", err=True)
        return result.returncode
    except FileNotFoundError as e:
        click.echo(f"ERROR: could not launch: {e}", err=True)
        return 1
