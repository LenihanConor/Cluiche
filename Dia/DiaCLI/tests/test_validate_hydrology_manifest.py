"""A5 HydrologyModule AC 1: throwaway fixtures under Cluiche/Tests/Fixtures/HydrologyManifest are accepted or
rejected by `dia validate manifest` (ordering after WorldStepModule/WeatherModule, hard dependencies present)."""
from pathlib import Path

from click.testing import CliRunner

from dia_cli.cli.cli_validate import cli as validate_cli

FIXTURES = Path(__file__).resolve().parents[3] / "Cluiche" / "Tests" / "Fixtures" / "HydrologyManifest"


def _run(fixture_dir):
    return CliRunner().invoke(validate_cli, ["manifest", "--path", str(FIXTURES / fixture_dir / "host.diagame")])


def test_fixture_valid_has_no_errors():
    result = _run("valid")
    assert result.exit_code == 0, result.output


def test_fixture_negative_order_rejected():
    result = _run("negative_order")
    assert result.exit_code == 1 and "REQUIRES_TICK_AFTER_ORDER" in result.output
    assert "HydrologyModule" in result.output and "WorldStepModule" in result.output


def test_fixture_negative_missing_dependency_rejected():
    result = _run("negative_missing_dependency")
    assert result.exit_code == 1 and "REQUIRES_DEPENDENCY_MISSING" in result.output
    assert "HydrologyModule" in result.output and "WorldGenerationModule" in result.output
