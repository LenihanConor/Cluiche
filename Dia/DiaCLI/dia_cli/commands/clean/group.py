"""'dia clean' Click group -- housekeeping of generated output."""
import click

from .out_cmd import out


@click.group("clean")
def clean_group():
    """Prune generated output (old sessions, E2E run folders)."""


clean_group.add_command(out)
