"""'dia docs' Click group — deterministic documentation management commands."""
import click

from .capabilities_cmd import capabilities
from .plan_cmd import plan
from .registry_cmd import registry
from .stage_registry_cmd import stage_registry
from .spec_done_cmd import spec_done
from .vcxproj_cmd import vcxproj_add, vcxproj_repair
from .backlog_cmd import backlog
from .spec_scaffold_cmd import spec_scaffold
from .test_scaffold_cmd import test_scaffold
from .precommit_cmd import precommit
from .value_reference import value_reference
from .rename_cmd import rename


@click.group("docs")
def docs_group():
    """Deterministic documentation and plan management (zero AI tokens)."""


docs_group.add_command(capabilities)
docs_group.add_command(plan)
docs_group.add_command(registry)
docs_group.add_command(stage_registry, "stage-registry")
docs_group.add_command(spec_done, "spec-done")
docs_group.add_command(vcxproj_add, "vcxproj-add")
docs_group.add_command(vcxproj_repair, "vcxproj-repair")
docs_group.add_command(backlog)
docs_group.add_command(spec_scaffold, "spec-scaffold")
docs_group.add_command(test_scaffold, "test-scaffold")
docs_group.add_command(precommit)
docs_group.add_command(value_reference, "value-reference")
docs_group.add_command(rename)
