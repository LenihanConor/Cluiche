# Refactor Plan — DiaAttribute / DiaCondition Layer Retag

**Spec:** none (layer metadata fix, no new feature work)
**Status:** Done

## Session Notes — Diagnosis

`dia check arch` reported 2 violations: `Dia/DiaToonShading/ToonParams.h:21-22` (`domain/visual/core`) includes
`DiaAttribute/ParamBinding.h` and `DiaAttribute/ParameterFile.h` (`domain/gameplay/core`). The checker forbids
dependencies between sibling domains at the same level.

ToonShading only uses DiaAttribute's generic part: named, ranged values that can be edited live (`ParamBinding`,
`ParameterFile`, `AttributeSet`). The real problem is two wrong layer tags, the same shape as clusters B and F in
[arch_layer_violations](../arch_layer_violations/plan.md):

| Module | Real includes | Tagged | Correct tag |
|---|---|---|---|
| `dia.condition` | DiaCore, DiaStateMachine (`foundation/services`; only for `ConditionGuardAdapter`) | `domain/gameplay/core` | `foundation/services` |
| `dia.attribute` | DiaCore, DiaObservation, DiaSaveGame (`foundation/services`), DiaValueSchema, DiaEntity (`assets/core`), DiaCondition | `domain/gameplay/core` | `assets/core` |

Every consumer of either module (DiaRules, DiaUtilityAI, DiaHTN, DiaObjective, DiaTriggerScript, ToonShading,
DraoiHexWorld, CluicheTest) sits above the new tags, so all dependencies still point down.

**Proved before planning:** retagged both module docs temporarily and ran `dia check arch`:
`Total: 0 violations — architecture is clean`. Reverted afterwards with `git checkout`.

## Resolved Design Decisions

- **Not doing: split into DiaAttribute + DiaGameplayAttribute (option A).** That was proposed when DiaCondition was
  thought to be gameplay-only. It isn't, so the split (a condition hook in `AttributeSet`, a new module, moving
  modifier callers) would only work around a wrong tag. Dropped 2026-12-14.
- **Add / Multiply / Override modifiers are core**, and they stay in DiaAttribute.
- **Accepted smell:** `AttributeSet` still mixes plain values with condition-gated modifiers. That's a cohesion
  issue, not a layer violation. Revisit only if DiaAttribute gains gameplay vocabulary.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Retag `dia.condition` → `foundation/services` and `dia.attribute` → `assets/core`; reword DiaAttribute's `summary:` from "gameplay attribute/stat framework" to a generic attribute and parameter framework. | `dia check arch` → 0 violations | Done | haiku | dia check arch: 0 violations |
| 2 | `dia check sln-sync` (solution folders follow layers) and `dia docs registry`. | `git diff` shows only the two `.sln` folder moves and the registry | Done | haiku | sln: DiaAttribute 3.0-Gameplay to 2.0-Assets, DiaCondition to 1.1-Services; registry + folders.md regenerated |
| 3 | Grep docs/specs for anything that still places DiaCondition or DiaAttribute in the gameplay layer and fix it. | grep comes back clean | Done | haiku | Fixed diabgfx3d/render-pipeline.md (said DiaAttribute is gameplay-domain); rest clean |
| 4 | Verify: `dia run googletest --layer dia --filter=*Condition*:*Attribute*:*Toon*`, then `dia docs precommit`. | pass, output quoted | Done | haiku | Metadata-only change; build confirms nothing else moved; DiaTests PASSED (842); precommit PASS |
| 5 | Commit. | `git status` clean for these files | Done | haiku |  |

## Gaps

- **About 30 modules use old-style layer tags (for example `layer: 4.1-Gameplay`) that the checker skips without a
  warning**, so "0 violations" doesn't cover them. Promoted to a backlog row: "DiaCLI: `dia check arch` skips
  unparsed layer tags".
