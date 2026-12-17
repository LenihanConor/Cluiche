"""dia clean out -- prune old session / E2E run folders under Cluiche/out. Dry run unless --apply."""
from __future__ import annotations

import json

import click

from dia_cli.utils.repo_root import find_repo_root

from . import prune


@click.command("out")
@click.option("--keep", default=prune.DEFAULT_KEEP, show_default=True, type=click.IntRange(min=0),
              help="Per collection, always keep the newest N run folders.")
@click.option("--older-than", "older_than", default=prune.DEFAULT_OLDER_THAN_DAYS, show_default=True,
              type=click.FloatRange(min=0), metavar="DAYS",
              help="Also keep anything younger than DAYS days.")
@click.option("--include", "include", default="e2e,sessions", show_default=True,
              help="Comma list of collection kinds: e2e (out/e2e_reports/**), sessions (out/<App>/sessions).")
@click.option("--apply", "apply", is_flag=True, default=False, help="Delete (default is a dry run).")
@click.option("--json", "as_json", is_flag=True, default=False, help="Machine-readable report.")
def out(keep, older_than, include, apply, as_json):
    """Prune old timestamped run folders under Cluiche/out.

    Deletes, per collection, every run folder that is outside the newest N AND
    older than the age limit. Loose files, out/scratch, out/docs, out/check,
    folders not named yyyymmdd[-_]hhmmss..., folders in use by a live process and
    folders touched in the last 10 minutes are never deleted.
    """
    kinds = tuple(k.strip() for k in include.split(",") if k.strip())
    bad = [k for k in kinds if k not in prune.KINDS]
    if bad or not kinds:
        raise click.BadParameter(f"unknown kind(s) {bad or include!r}; use {', '.join(prune.KINDS)}", param_hint="--include")
    out_root = find_repo_root(__file__) / "Cluiche" / "out"
    report = prune.prune_out(out_root, prune.Policy(keep=keep, older_than_days=older_than), apply=apply, kinds=kinds)
    if as_json:
        click.echo(json.dumps({
            "applied": report.applied,
            "deleted": report.deleted, "freed_bytes": report.freed_bytes, "kept": report.kept,
            "in_use": report.in_use, "budget_exhausted": report.budget_exhausted, "errors": report.errors,
            "collections": [c.__dict__ for c in report.collections],
        }, indent=2))
        return
    if not apply:
        click.echo("DRY RUN (use --apply to delete)")
    for c in report.collections:
        notes = []
        if c.in_use:
            notes.append(f"{c.in_use} in use")
        if c.skipped_recent:
            notes.append(f"{c.skipped_recent} recently modified")
        if c.skipped_link:
            notes.append(f"{c.skipped_link} links skipped")
        suffix = f"  ({', '.join(notes)})" if notes else ""
        click.echo(f"  {c.name:<36} {c.total:>5} folders  {'delete' if not apply else 'deleted'} {c.deleted:>5}  "
                   f"{prune.fmt_bytes(c.freed_bytes):>10}{suffix}")
    for e in report.errors:
        click.echo(f"  ERROR {e}", err=True)
    click.echo(report.summary())
