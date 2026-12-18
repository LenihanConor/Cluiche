"""Tests for dia scaffold plugin command."""
from __future__ import annotations

from pathlib import Path
from unittest.mock import patch

import pytest
from click.testing import CliRunner

from dia_cli.cli_main import cli
from dia_cli.commands.scaffold.plugin_cmd import _derive_names, plugin


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def _build_fake_repo(tmp_path: Path) -> Path:
    """Create minimum fake repo for scaffold plugin."""
    real = Path(__file__).resolve().parents[3]
    for rel in ("Cluiche/Cluiche.sln", "Cluiche/CluicheEditor/CluicheEditor.vcxproj",
                "Cluiche/CluicheEditor/CluicheEditor.vcxproj.filters",
                "Cluiche/Tests/E2E/plans/cluicheeditor/default.json"):
        dest = tmp_path / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes((real / rel).read_bytes())
    (tmp_path / "docs/specs/applications/dia/systems/diaarchitecture").mkdir(parents=True)  # sln-sync folders doc
    (tmp_path / "pipeline.toml").write_text(
        '[targets.cluicheeditor.deploy]\nui_builds = [\n  { cwd = "Dia/DiaA/UI", cmd = "x" }\n]\n'
        'rules = [\n  { src = "Dia/DiaPipelineEditor/UI/dist/*", dest = "$(OutDir)plugins/pipelineeditor/" },\n]\n',
        encoding="utf-8",
    )
    return tmp_path


# ---------------------------------------------------------------------------
# Name derivation tests
# ---------------------------------------------------------------------------

class TestDeriveNames:
    def test_pipeline_editor(self):
        n = _derive_names("PipelineEditor")
        assert n["project_name"] == "DiaPipelineEditor"
        assert n["plugin_class"] == "DiaPipelineEditorPlugin"
        assert n["namespace_name"] == "PipelineEditor"
        assert n["plugin_id_lower"] == "pipelineeditor"
        assert n["ui_path"] == "dia://plugins/pipelineeditor/index.html"

    def test_audio_mixer(self):
        n = _derive_names("AudioMixer")
        assert n["project_name"] == "DiaAudioMixer"
        assert n["plugin_class"] == "DiaAudioMixerPlugin"

    def test_simple_name(self):
        n = _derive_names("Profiler")
        assert n["project_name"] == "DiaProfiler"
        assert n["ui_path"] == "dia://plugins/profiler/index.html"


# ---------------------------------------------------------------------------
# CLI discovery
# ---------------------------------------------------------------------------

def test_plugin_command_discovered():
    runner = CliRunner()
    result = runner.invoke(cli, ["scaffold", "--help"])
    assert result.exit_code == 0
    assert "plugin" in result.output


def test_plugin_help():
    runner = CliRunner()
    result = runner.invoke(cli, ["scaffold", "plugin", "--help"])
    assert result.exit_code == 0
    assert "NAME" in result.output
    assert "--layout" in result.output
    assert "--dry-run" in result.output


# ---------------------------------------------------------------------------
# Scaffold output
# ---------------------------------------------------------------------------

EXPECTED = [
    "DiaTestEditorPlugin.h",
    "DiaTestEditorPlugin.cpp",
    "dia.testeditor.architecture.module.md",
    "DiaTestEditor.vcxproj",
    "DiaTestEditor.vcxproj.filters",
    "UI/package.json",
    "UI/tsconfig.json",
    "UI/vite.config.ts",
    "UI/src/index.html",
    "UI/src/main.tsx",
    "UI/src/App.tsx",
    "UI/src/App.test.tsx",
    "UI/src/test/setup.ts",
]


def _run(repo: Path, *extra: str, name="TestEditor"):
    with patch("dia_cli.commands.scaffold.plugin_cmd.find_repo_root", return_value=repo):
        return CliRunner().invoke(cli, ["scaffold", "plugin", name, *extra])


def _read(repo: Path, rel: str, name="TestEditor") -> str:
    return (repo / "Dia" / f"Dia{name}" / rel).read_text(encoding="utf-8")


def _snapshot(root: Path):
    return {str(p.relative_to(root)): p.read_bytes() for p in root.rglob("*") if p.is_file()}


class TestFullRun:
    def test_file_set(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        result = _run(repo)
        assert result.exit_code == 0, result.output
        base = repo / "Dia" / "DiaTestEditor"
        found = sorted(str(p.relative_to(base)).replace("\\", "/") for p in base.rglob("*") if p.is_file())
        assert found == sorted(EXPECTED)

    def test_tsconfig_pins_single_react_types(self, tmp_path):
        # DiaEditorUI ships its own node_modules; without paths a fresh install drifts
        # @types/react/csstype between the two and tsc fails inside DiaEditorUI sources.
        repo = _build_fake_repo(tmp_path)
        _run(repo)
        import json
        paths = json.loads(_read(repo, "UI/tsconfig.json"))["compilerOptions"]["paths"]
        assert paths["react"] == ["./node_modules/@types/react"]

    def test_plugin_content(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        _run(repo)
        h = _read(repo, "DiaTestEditorPlugin.h")
        assert "EditorPluginBase" in h
        cpp = _read(repo, "DiaTestEditorPlugin.cpp")
        assert 'REGISTER_EDITOR_PLUGIN(DiaTestEditorPlugin, "DiaTestEditor")' in cpp
        assert "testeditor.get_state" in cpp
        assert "CommandEffect::kObserve" in cpp
        assert "DeregisterActionsForOwner" in cpp
        assert "dia://plugins/testeditor/index.html" in cpp
        assert "{{" not in cpp and "{{" not in h

    def test_layouts(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        _run(repo, "--layout", "fullscreen")
        assert "LayoutMode::kFullScreen" in _read(repo, "DiaTestEditorPlugin.cpp")
        repo2 = _build_fake_repo(tmp_path / "b")
        _run(repo2, "--layout", "dockable")
        assert "LayoutMode::kDockable" in _read(repo2, "DiaTestEditorPlugin.cpp")

    def test_ui_has_testids_and_build(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        _run(repo)
        app = _read(repo, "UI/src/App.tsx")
        assert "data-testid" in app and "<button" in app
        assert '"build": "tsc && vite build"' in _read(repo, "UI/package.json")
        assert "vitest" in _read(repo, "UI/package.json")
        assert "describe(" in _read(repo, "UI/src/App.test.tsx")

    def test_module_doc_frontmatter(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        _run(repo)
        doc = _read(repo, "dia.testeditor.architecture.module.md")
        assert doc.startswith("---\nschema: dia.module.v1\n")
        assert "module_id: dia.testeditor" in doc
        assert doc.count("---") == 2

    def test_vcxproj_lists_all_files(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        _run(repo)
        proj = _read(repo, "DiaTestEditor.vcxproj")
        assert "<ProjectName>DiaTestEditor</ProjectName>" in proj
        assert '<ClCompile Include="DiaTestEditorPlugin.cpp" />' in proj
        assert '<ClInclude Include="DiaTestEditorPlugin.h" />' in proj
        assert 'None Include="dia.testeditor.architecture.module.md"' in proj
        assert 'None Include="UI\\src\\App.tsx"' in proj
        assert "{{" not in proj
        filt = _read(repo, "DiaTestEditor.vcxproj.filters")
        assert 'None Include="UI\\src\\App.test.tsx"' in filt
        assert "{{" not in filt

    def test_guid_is_deterministic(self, tmp_path):
        r1 = _build_fake_repo(tmp_path / "a")
        r2 = _build_fake_repo(tmp_path / "b")
        _run(r1)
        _run(r2)
        assert _read(r1, "DiaTestEditor.vcxproj") == _read(r2, "DiaTestEditor.vcxproj")

    def test_pipeline_toml_patched_and_idempotent(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        _run(repo)
        text = (repo / "pipeline.toml").read_text(encoding="utf-8")
        assert text.count('cwd = "Dia/DiaTestEditor/UI"') == 1
        assert "node node_modules/typescript/bin/tsc && node node_modules/vite/bin/vite.js build" in text
        assert 'src = "Dia/DiaTestEditor/UI/dist/*"' in text
        assert 'src = "Dia/DiaTestEditor/UI/dist/assets/*"' in text
        import tomllib
        tomllib.loads(text)
        _run(repo, "--force")
        assert (repo / "pipeline.toml").read_text(encoding="utf-8") == text


class TestDryRunAndForce:
    def test_dry_run_lists_everything_writes_nothing(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        before = _snapshot(repo)
        result = _run(repo, "--dry-run")
        assert result.exit_code == 0, result.output
        for rel in EXPECTED:
            assert rel in result.output
        assert "pipeline.toml" in result.output
        assert _snapshot(repo) == before

    def test_rerun_refuses_without_force(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        assert _run(repo).exit_code == 0
        before = _snapshot(repo)
        result = _run(repo)
        assert result.exit_code != 0
        assert "--force" in result.output
        assert _snapshot(repo) == before

    def test_rerun_with_force_succeeds(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        _run(repo)
        target = repo / "Dia/DiaTestEditor/DiaTestEditorPlugin.h"
        target.write_text("changed", encoding="utf-8")
        result = _run(repo, "--force")
        assert result.exit_code == 0, result.output
        assert "EditorPluginBase" in target.read_text(encoding="utf-8")

    def test_missing_ui_builds_writes_nothing(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        (repo / "pipeline.toml").write_text("[deploy]\n", encoding="utf-8")
        before = _snapshot(repo)
        result = _run(repo)
        assert result.exit_code != 0
        assert _snapshot(repo) == before


class TestEditorWiring:
    PROJ = "Cluiche/CluicheEditor/CluicheEditor.vcxproj"

    def _wired(self, repo):
        proj = (repo / self.PROJ).read_text(encoding="utf-8")
        sln = (repo / "Cluiche/Cluiche.sln").read_text(encoding="utf-8")
        plan = (repo / "Cluiche/Tests/E2E/plans/cluicheeditor/default.json").read_text(encoding="utf-8")
        return proj, sln, plan

    def test_each_edit_lands(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        result = _run(repo)
        assert result.exit_code == 0, result.output
        proj, sln, plan = self._wired(repo)
        assert '<ClCompile Include="..\\..\\Dia\\DiaTestEditor\\DiaTestEditorPlugin.cpp" />' in proj
        assert '<ProjectReference Include="..\\..\\Dia\\DiaTestEditor\\DiaTestEditor.vcxproj">' in proj
        assert proj.count("$(LibOutDir)DiaTestEditor.lib;") == 2
        assert 'Project("{8BC9CEB8-8B4A-11D0-8D11-00A0C91BC942}") = "DiaTestEditor"' in sln
        import json
        scenarios = json.loads(plan)["scenarios"]
        assert "scenarios/cluicheeditor/testeditor/test_testeditor_load.py" in scenarios
        assert scenarios[:4] == json.loads(
            (Path(__file__).resolve().parents[3] / "Cluiche/Tests/E2E/plans/cluicheeditor/default.json")
            .read_text(encoding="utf-8"))["scenarios"][:4]
        journey = (repo / "Cluiche/Tests/E2E/scenarios/cluicheeditor/testeditor/test_testeditor_load.py")
        text = journey.read_text(encoding="utf-8")
        assert 'get_state_cmd="testeditor.get_state"' in text
        assert 'ready_testid="testeditor-root"' in text
        assert 'PLUGIN = "DiaTestEditor"' in text
        assert "{{" not in text
        compile(text, "journey", "exec")
        assert "testeditor-root" in _read(repo, "UI/src/App.tsx").replace("{{Lower}}", "testeditor") or \
            'data-testid="testeditor-root"' in _read(repo, "UI/src/App.tsx")

    def test_idempotent_with_force(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        assert _run(repo).exit_code == 0
        after_first = _snapshot(repo)
        result = _run(repo, "--force")
        assert result.exit_code == 0, result.output
        assert _snapshot(repo) == after_first

    def test_dry_run_lists_wiring_and_writes_nothing(self, tmp_path):
        repo = _build_fake_repo(tmp_path)
        before = _snapshot(repo)
        result = _run(repo, "--dry-run")
        assert result.exit_code == 0, result.output
        for needle in ("CluicheEditor.vcxproj", "Cluiche.sln", "default.json", "test_testeditor_load.py"):
            assert needle in result.output
        assert _snapshot(repo) == before
