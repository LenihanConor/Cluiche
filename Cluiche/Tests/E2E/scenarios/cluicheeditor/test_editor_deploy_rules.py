"""plugin-smoke-journeys Task 1 (AC3): deploy-rule check. Real repo plus synthetic pipeline.toml text."""
import re
import sys
from pathlib import Path

E2E_DIR = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(E2E_DIR))

import editor_deploy_rules as edr  # noqa: E402

REAL_TOML = (edr.REPO_ROOT / "pipeline.toml").read_text(encoding="utf-8")


def _without(text, needle):
    """Drop every copy-rule line containing needle."""
    return "\n".join(l for l in text.splitlines() if needle not in l)


def test_real_repo_passes_for_every_plugin():
    r = edr.check_deploy_rules()
    assert edr.failed_plugins(r) == {}, edr.format_failures(r)
    assert r["DiaEconomyInspector"]["status"] == "ok"
    assert r["HelloEditorPlugin"]["status"] == "ok"  # via the Assets recursive glob


def test_no_ui_plugin_reported_explicitly():
    r = edr.check_deploy_rules()
    assert r["GameConnectionEditorPlugin"]["status"] == "no_ui"


def test_known_no_ui_source_is_reported_not_silent():
    r = edr.check_deploy_rules()
    assert r["DiaAIInspector"]["status"] == "no_ui_source"
    assert "aiinspector" in r["DiaAIInspector"]["reason"]


def test_missing_rule_fails_naming_the_plugin():
    text = _without(REAL_TOML, "plugins/economyinspector/")
    r = edr.check_deploy_rules(pipeline_text=text)
    assert set(edr.failed_plugins(r)) == {"DiaEconomyInspector"}
    assert "DiaEconomyInspector" in edr.format_failures(r)


def test_assets_subfolder_rule_alone_is_not_enough():
    text = _without(REAL_TOML, 'dest = "$(OutDir)plugins/economyinspector/" }')
    assert "plugins/economyinspector/assets/" in text
    r = edr.check_deploy_rules(pipeline_text=text)
    assert r["DiaEconomyInspector"]["status"] == "missing"


def test_dest_case_is_ignored():
    text = REAL_TOML.replace("plugins/economyinspector/", "plugins/EconomyInspector/")
    r = edr.check_deploy_rules(pipeline_text=text)
    assert r["DiaEconomyInspector"]["status"] == "ok"
    mixed = _without(REAL_TOML, "plugins/EntityTemplateEditor/").replace("$(OutDir)plugins/", "$(OutDir)Plugins/", 1)
    assert edr.check_deploy_rules(pipeline_text=mixed)["DiaEntityTemplateEditor"]["status"] == "missing"


def test_src_must_bring_in_ui_not_unrelated_files():
    text = _without(REAL_TOML, "plugins/schemabrowser/") + \
        '\n  { src = "Dia/DiaSchemaBrowser/Docs/*", dest = "$(OutDir)plugins/schemabrowser/" }\n'
    assert edr.check_deploy_rules(pipeline_text=text)["DiaSchemaBrowser"]["status"] == "missing"


def test_missing_assets_glob_fails_the_editor_builtin_plugins():
    text = _without(REAL_TOML, "Dia/DiaEditor/Plugin/Assets/**/*")
    failed = edr.failed_plugins(edr.check_deploy_rules(pipeline_text=text))
    assert {"HelloEditorPlugin", "HomeEditorPlugin", "OutputConsoleEditorPlugin", "PluginBrowserEditorPlugin"} \
        <= set(failed)


def test_parse_rules_normalizes_dest():
    rules = edr.parse_rules('{ src = "A/UI/*", dest = "$(OutDir)Plugins\\\\Foo" }')
    assert rules == [("A/UI/*", "plugins/foo/")]
    assert re.search(r"\{ src", REAL_TOML)
