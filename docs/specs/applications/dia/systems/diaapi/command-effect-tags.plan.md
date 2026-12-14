**Spec:** @docs/specs/applications/dia/systems/diaapi/command-effect-tags.md
**Status:** In Progress

Task order follows the spec: rename first so later tasks edit final paths; types; per-registry migration (embed `CommandMeta` and tag in the same edit); risk checks; flow editor fold-in; DiaChat; gap audit.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Rename `Dia/DiaEditor/EditorAPI/` to `EditorActions/`, `EditorAPIHealthReporter` to `EditorActionsHealthReporter`; update includes (~67 files), vcxproj + filters, module doc, "DiaEditorAPI" in docs (not archive/history) | AC-0: build, `dia check deps`, `dia docs precommit`, grep | Done | sonnet | Renamed; Dia Editor tests + CluicheEditor compile pass; deps OK. Precommit: 2 pre-existing vcxproj-sync errors. Py strings still say EditorAPI (tasks 10/11) |
| 2 | Add `CommandEffect.h` (enum, `CommandEffectToString`, `CommandRisk`, `CommandRiskCheck`) and `CommandMeta.h` (+ `CommandMetaToJson`) to DiaAPI | RED-GREEN: enum strings, defaults, JSON shape | Done | sonnet | RED C1083, GREEN 17 tests (13 new). ValueParamToJson uses editor shape ('values' key); task 6 must reconcile with DebugServer AppendParams ('enum', always-on keys) |
| 3 | Migrate DiaAPI `CommandInfo` / `CommandInfoJson` registrants to `CommandMeta meta` + tag (observe/control/destructive per rule of thumb) | AC-1: build + `dia run googletest --layer dia` | Done | haiku | Sonnet (not haiku): category StringCRC->const char*. dia 15771, cow 4431, cluiche 1114 pass. Tagged all prod commands; WorldBundle *.save_as/terrain.bake/set_default left control (debatable) |
| 4 | Migrate sim-hosted `SimHelpInfo` / `SimHelpStored` registrants to `meta`; queries report observe | AC-1, AC-2 groundwork: build + filter DebugServer/Sim | Done | haiku | Sonnet. dia 15774, cow 4451, cluiche 1115 pass. Queries forced observe at store time; effect carried in SimRegistrationMessage (extra). Param/Records helpers + weather params/influence tagged destructive (worst case). No RED shown (new tests didn't compile pre-change) |
| 5 | Migrate `EditorActionDescriptor` / `EditorActionEntry` registrants to `meta` + tag; `RegisterAction` rejects `kCallerThread` with non-observe effect; tag existing caller-thread actions observe | RED-GREEN AC-1c | Pending | sonnet | |
| 6 | Single JSON writer: DebugServer `BuildMergedCommandList` / `ApiDetail`, `EditorActionParamToJson`, `EditorActionPythonModule`, DiaChatPlugin `manifest_getter` all use `CommandMetaToJson`; add `effect`, `hasRiskCheck` | RED-GREEN AC-1b, AC-2, AC-5 | Pending | sonnet | |
| 7 | `CheckCommandRisk` in DiaAPI (+ `riskCheck` on commands) | RED-GREEN AC-3 | Pending | sonnet | |
| 8 | `EditorActionRegistry::CheckActionRisk` + `actions.check_risk` action | RED-GREEN AC-4 | Pending | sonnet | |
| 9 | Flow editor: `RiskAssessor::AssessType`, `manifest.applyCommand` risk check, tag other actions, remove `risk.check`/`risk.confirm`/`HandleRiskCheck` | RED-GREEN AC-6, AC-7, AC-8 | Pending | sonnet | |
| 10 | DiaChat `_is_destructive` driven by `effect` + `actions.check_risk`; confirmation shows risk description | RED-GREEN AC-9 (pytest) | Pending | sonnet | |
| 11 | Gap audit + edge-case tests; docs (module docs, diaapi spec Public Interface); `dia check spec-sync` | exhaustive pass | Pending | sonnet | |
