"""dia run <target> — pipeline (compile + deploy) then launch the target."""
import click
from dia_cli.utils.session_lock import with_session_lock
from pathlib import Path

from dia_cli.utils.repo_root import find_repo_root
from dia_cli.cli.launch import PERF_OPTION_HELP, layer_option, parse_layers, perf_args


_CONFIG_ALIASES = {"Asan": "Debug-Asan", "Ubsan": "Debug-Ubsan"}


def _resolve_full_suite_config(repo_root: Path, target: str) -> str:
    """Return full_suite_config for target from pipeline.toml, or 'Release' on any failure."""
    try:
        from dia_cli.commands.pipeline.pipeline_config import load_pipeline_config
        pipeline_config = load_pipeline_config(repo_root)
        t = pipeline_config.targets.get(target)
        return t.full_suite_config if t else "Release"
    except Exception:
        return "Release"


@click.command()
@click.argument("target")
@click.option("--config", default=None, metavar="CONFIG",
              help="Build configuration: Debug, Release, Asan, or Ubsan (default: Debug, or Release with --all).")
@click.option("--filter", "filter_pattern", default=None, metavar="PATTERN",
              help="For googletest: pass --gtest_filter=PATTERN.")
@click.option("--verbose", is_flag=True, default=False,
              help="For googletest: show verbose output.")
@click.option("--no-build", "no_build", is_flag=True, default=False,
              help="Skip pipeline, just launch (same as 'dia launch').")
@click.option("--build-only", "build_only", is_flag=True, default=False,
              help="Run pipeline without launching.")
@click.option("--force", is_flag=True, default=False,
              help="Force pipeline rebuild even if up to date.")
@click.option("--all", "run_all", is_flag=True, default=False,
              help="For googletest: include SLOW_* suites (default excludes them).")
@click.option("--shards", default=0, metavar="N", type=int,
              help="For googletest: run in N parallel shards (0=disabled, omit for cpu_count-1).")
@layer_option
@click.option("--source", "source", default=None, metavar="PATH",
              help="Absolute path passed as --dev-alias source=PATH (default: Cluiche/Assets/<app>).")
@click.option("--perf", "perf", is_flag=False, flag_value="", default=None, metavar="[SECONDS]",
              help=PERF_OPTION_HELP)
@click.option("--stage", "stage", default=None, metavar="NAME",
              help="Launch this stage from Boot (validated before the build).")
@click.option("--preset", "preset", default=None, metavar="NAME",
              help="With --stage: launch preset declared by that stage.")
@click.pass_context
@with_session_lock("dia run")
def cli(ctx, target, config, filter_pattern, verbose, no_build, build_only, force, run_all, shards, layers, source, perf, stage, preset):
    """Run the full pipeline then launch a target.

    TARGET is any target in pipeline.toml (see `dia launch --help`).

    Equivalent to: dia pipeline --target TARGET && dia launch TARGET
    """
    # Resolve config: explicit wins; --all without explicit → full_suite_config; else "Debug"
    if config is None:
        if run_all and not no_build:
            config = _resolve_full_suite_config(find_repo_root(__file__), target) or "Release"
        else:
            config = "Debug"
    config = _CONFIG_ALIASES.get(config, config)
    repo_root = find_repo_root(__file__)
    layer_set = parse_layers(layers)

    from dia_cli.cli.launch import auto_clean_for_target
    auto_clean_for_target(repo_root, target)

    if stage or preset:
        from dia_cli.cli.launch import check_launch_selection
        from dia_cli.commands.pipeline.pipeline_config import load_pipeline_config, PipelineConfigError
        try:
            error = check_launch_selection(repo_root, load_pipeline_config(repo_root), target, stage, preset)
        except PipelineConfigError as e:
            error = str(e)
        if error:
            click.echo(f"ERROR: {error}", err=True)
            ctx.exit(2)
            return

    suite_names = None
    if not no_build:
        suite_names = _route_filter(repo_root, target, config, filter_pattern, layer_set)
        exit_code = _run_pipeline(ctx, repo_root, target, config, force, layer_set, suite_names)
        if exit_code != 0:
            ctx.exit(exit_code)
            return

    if build_only:
        ctx.exit(0)
        return

    from dia_cli.cli.launch import launch_target
    exit_code = launch_target(
        target=target,
        config=config,
        filter_pattern=filter_pattern,
        verbose=verbose,
        run_all=run_all,
        shards=shards,
        source_override=source,
        extra_args=perf_args(perf),
        stage=stage,
        preset=preset,
        layers=layer_set,
        suite_names=suite_names,
    )
    ctx.exit(exit_code)


def _route_filter(repo_root: Path, target: str, config: str, filter_pattern, layers) -> "list[str] | None":
    """Suite names a `--filter` without `--layer` narrows the build and run to (DiaTestSuites F5), or
    None when routing does not apply. Prints the routing line."""
    if not filter_pattern or layers is not None:
        return None
    from dia_cli.commands.pipeline.pipeline_config import load_pipeline_config, PipelineConfigError
    try:
        t = load_pipeline_config(repo_root).targets.get(target)
    except PipelineConfigError:
        return None
    if t is None or not t.suites:
        return None
    from dia_cli.commands.test.suite_router import route_and_report
    selected, _ = route_and_report(repo_root, t.suites, config, filter_pattern, click.echo)
    return [s.name for s in selected]


def _run_pipeline(ctx, repo_root: Path, target: str, config: str, force: bool, layers=None,
                  suite_names=None) -> int:
    from dia_cli.commands.pipeline.pipeline_config import load_pipeline_config, PipelineConfigError
    from dia_cli.commands.pipeline.pipeline_runner import run_pipeline

    try:
        pipeline_config = load_pipeline_config(repo_root)
    except PipelineConfigError as e:
        click.echo(f"ERROR: {e}", err=True)
        return 2

    if target not in pipeline_config.targets:
        known = ", ".join(sorted(pipeline_config.targets))
        click.echo(f"ERROR: unknown target '{target}' (known: {known})", err=True)
        return 2

    try:
        pipeline_config = pipeline_config.select_layers(target, layers)
    except PipelineConfigError as e:
        click.echo(f"ERROR: {e}", err=True)
        return 2

    if suite_names is not None:
        pipeline_config = pipeline_config.select_suites_by_name(target, suite_names)

    # Reuse the root `dia` command's own OutputContext (honours a --log-json
    # override, e.g. DiaConsole's per-execution NDJSON path) instead of always
    # creating a disconnected one -- confirmed as a real bug: `dia run` always
    # wrote to the default Cluiche/out/DiaCLI/logs/<system>/last-run.ndjson
    # regardless of --log-json, so DiaConsole's tailed file never received any
    # event at all and reported "execution failed" even on a real PASSED run.
    # Mirrors dia_cli/cli/pipeline.py's identical fallback pattern.
    output = ctx.obj.output if ctx.obj and hasattr(ctx.obj, "output") else None
    if output is None:
        from dia_cli.utils.dia_output import OutputContext
        log_dir = repo_root / "Cluiche" / "out" / "DiaCLI" / "logs"
        output = OutputContext(log_dir=log_dir)

    stages = pipeline_config.targets[target].stages

    exit_code = run_pipeline(
        config=pipeline_config,
        target=target,
        stages=stages,
        build_config=config,
        force=force,
        output=output,
        repo_root=repo_root,
    )
    built = pipeline_config.targets[target].suites
    if exit_code == 0 and built:
        from dia_cli.commands.test import suite_index
        suite_index.refresh_index(repo_root, built, config)
    return exit_code
