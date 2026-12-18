# Plan: DiaAttribute Curve Kind (DiaAttribute Feature, curve kind)

**Spec:** @docs/specs/applications/dia/systems/diaattribute/curve-kind.md
**Status:** Not Started
**System plan:** @docs/specs/applications/dia/systems/diaattribute/diaattribute.plan.md (add a row on approval)

**Start conditions:**
- The spec is `Approved` by the user. **Dia edits are not pre-approved** (AD-001): the spec's approval is the approval, and the spec's Files Touched table is the whole list. Anything outside it (a new Dia header not named, an edit to another Dia module, the DiaMaths move is in the table, as decision U10) stops and asks.
- Built and used as is: `ParameterFile`, `ParamBinding`, `AttributeSchema::FromValueSchema`, `WriteDefaultsInPlace`, the DiaValueSchema conformance fixtures (all from Parameter Files, Done).
- Open Design Question 1 is answered by the user's approval of the spec; if answered the other way, re-plan the Set/ApplyPack tasks. U10 (move `ResponseCurve` to DiaMaths, no forwarding header) is decided.
- Downstream: DraoiHexWorldEcology Feature 1 (Data & Flow Graph) needs this feature **Done** before its sidecar curve tasks.

**Layer placement.** Dia only, plus one CoW file.
- `Dia/DiaMaths/` (namespace `Dia::Maths`, receives `ResponseCurve`), `Dia/DiaUtilityAI/` (namespace `Dia::UtilityAI`), `Dia/DiaValueSchema/` (`Dia::ValueSchema`), `Dia/DiaAttribute/` (`Dia::Attribute`), `Dia/DiaCLI/dia_cli/commands/validate/`.
- CoW: `Cluiche/CoW/Shared/Debug/ParamCommandHelper.h/.cpp` (the params command path; AC 17).
- Tests: `Dia/Tests/DiaTests/` (`--layer dia`), `Cluiche/CoW/Tests/WorldSimKit/` (`--layer cow`), CLI `pytest` for the validator.
- No Draoi edit. **Dia edits need their own approval** (not covered by the ecology pre-approval U4).

## Implementation Patterns

### ResponseCurve move (tasks 2, 3) and bell (tasks 4, 5)
- Move: `git mv` `Dia/DiaUtilityAI/ResponseCurve.h/.cpp` to `Dia/DiaMaths/Core/ResponseCurve.h/.cpp`; namespace `Dia::UtilityAI` to `Dia::Maths` (`CurveShape` too); include path `<DiaMaths/Core/ResponseCurve.h>`. `dia docs vcxproj-add DiaMaths "Core\\ResponseCurve.h" --filter Core` (and .cpp), remove both items from `DiaUtilityAI.vcxproj` and filters. No forwarding header: change every include and name at once. Test files stay where they are (DiaUtilityAI test folder) until the bell tests, which go in a DiaMaths test folder. Verbatim behaviour: the existing `ResponseCurve*` and Utility suites are the proof.
- Bell: append `kBell` after `kStep` (ordinals 0 to 5 unchanged). Add a `float mWidth` member beside `mParam`. `Evaluate` clamps input to [0, 1] first (existing `Clamp01`), then `kBell: exp(-0.5 * ((x - mParam) / mWidth)^2)`, then the existing invert and `Clamp01`. `FromParts(shape, p, w, invert)` sets members directly (no JSON), clamps bell `w` to at least 0.001, and sets `mParam`/`mWidth` to 0 for shapes that do not use them.
- `LoadFromJson`: copy the style of the `step` branch for `"bell"`: `centre` (default 0.5) into `mParam`, `width` (default 0.25) into `mWidth`; non-numeric takes the default. Do not touch the other branches.
- Keep `ResponseCurve.h` free of any DiaAttribute or DiaUtilityAI include.

### DiaValueSchema (tasks 6 to 8)
- `ValueInfo.h`: append `Curve` to `ValueType` after `RefPairList`; add `Json::Value mDefaultCurve` on `ValueInfo` (copy semantics already handled by the `ValueList` wrapper warning in that header; check `TestValueInfoCopy.cpp` still passes).
- `ValueSchemaLoader.cpp`: `ParseType("curve")`; in the entry reader reject `min`, `max`, `bands`, `unit`, `valueType`-on-map-of-curve, require an object `default` with a known `shape`, validate members per the spec table with one private `ValidateCurveObject(const Json::Value&, std::string& why)`. DiaAttribute has its own strict parser (`CurveDef.h` table, below), so the two are kept in sync by the shared conformance fixtures. Failures use the existing `LoadFailure{mFile, mEntry, mReason}` shape.
- `ValueSchemaQuery.cpp`: type name `"curve"` and the `default` object in the query output. `ValueSchemaWriter.cpp`: `WriteDefaultsInPlace` replaces the entry's `default` object token (token-level scan already exists for numbers, strings, maps; extend it to brace-balanced object tokens).
- Conformance fixtures under `Dia/DiaValueSchema/Testing/Conformance/` (data files, every file needs an `expected.json` entry): `good-curve`, `bad-curve-unknown-shape`, `bad-curve-member-for-shape`, `bad-curve-out-of-range`, `bad-curve-no-default`, `bad-curve-default-not-object`, `bad-curve-min-max`, `bad-curve-map-value-type`.
- CLI `schema_rules.py`: add `curve` to `TYPES`, add rule `schema.bad-curve` mirroring the loader (the same list of rejections), keep `ENTRY_KEYS` as is (no new key). `data_rules.py`: a `curve` parameter has no `data.default-mismatch` meaning (parameters carry no base file); confirm nothing to change.

### DiaAttribute (tasks 9 to 12)
- `CurveShapeTable.h` (new, `Dia::Attribute`): the shape-name table (`kCurveShapeIds[7]`, in `Dia::Maths::CurveShape` order, with a `static_assert` on the count and bell ordinal) and the per-shape member names and ranges as `constexpr` data, so the strict parser and `CurveToJson` read one table. Includes `<DiaMaths/Core/ResponseCurve.h>`; no DiaUtilityAI header.
- `AttributeSchema.cpp`: in `FromValueSchema`, a `ValueType::Curve` entry calls a new `BuildCurve(e, err)` that appends four `AttributeDefinition`s through the existing `BuildColumn` path (shape as an Enum with the seven ids in `mEnumIdPool`, `p` and `w` as Float with the table ranges, `invert` as Bool) and records a `CurveEntry`. Copy/assign (`CopyPools`) must copy the curve table too (the class has explicit deep-copy rules).
- `ParameterFile.cpp`: `Merge` gets a curve branch beside the map branch: a curve key whose value is an object goes to a new `MergeCurve(key, curveEntry, v, policy, candidate, warnings, err)` that canonicalises the object into four column values (whole-object replace, shape defaults for missing members), canonicalises (unused columns 0, `-0.0` to `+0.0`) and writes the four candidate slots. A column key in a pack or `Set` is refused ("set the curve key"). `Set` fires one `OnAttributeChanged` per changed column through the existing bulk-commit path. `ToJson` writes curve objects (Full) or only changed curves (Diff). `SchemaHash` adds the curve entry bytes (key, tag byte, canonical default); document the layout in the existing comment in `ParameterFile.cpp`. `Hash()` needs no code change (columns are ordinary values).
- `ParamBinding.h`: `Kind::Curve` entry storing the four resolved column indices and a `ResponseCurve T::*`; `Resolve` coverage and kind-mismatch rules from the spec; `Snapshot` reads by index and assigns `ResponseCurve::FromParts(...)` (copy the `FloatMap` branch's index loop shape).
- Test files only touch `Dia/DiaAttribute/Testing/AttributeTestHelpers.h` for a `MakeCurveSidecarText(...)` builder.

### Command path (task 13)
- `ParamCommandHelper.cpp` validates and normalises per kind in `SetAction` and `Describe`, and rebuilds sidecar text in `save_defaults` (`Change` entries). Add a curve branch: `get` returns `CurveToJson`; `list` iterates `Schema().GetCurve(i)` for curve entries and skips the four column definitions (`curveRole != 0`); `set` calls `ParameterFile::CheckSet` on the object before enqueueing, and the queued mutation calls `Set`; `save_defaults` passes the curve object to `WriteDefaultsInPlace`. Follow the Enum and Bool branches' error wording (`Error("...", key)`).

### Verification cadence
- Per task: `dia run googletest --layer dia --filter="<Suite>*" --shards 2` (the move task runs the `ResponseCurve*`, UtilityAI and DiaMaths suites) (CLI tasks: `pytest` on the named files only). The CoW task uses `--layer cow`. The feature-wide filter runs only in the verification task. No full suite, no sanitizer, no mutation checks. No perf gate (a micro ballpark of `Snapshot` is enough, Debug only).

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Read-only inventory. Confirm and record: `ResponseCurve` members and its six JSON branches; **every include and use of `ResponseCurve`/`CurveShape` across `Dia/`, `Cluiche/`, Draoi, tests, DiaUtilityAIVisualDebugger, vcxproj and docs (grep list is the move checklist)**; DiaMaths conventions (folder, namespace, vcxproj filter, module yaml); every `ValueType` switch in `Dia/DiaValueSchema/` (`ValueSchemaQuery.cpp` names, `ValueSchemaWriter.cpp`, `ValueClamper.cpp`, `ValuesFromResolver.cpp`) and the CLI `TYPES`/`ENTRY_KEYS`; `AttributeSchema::BuildColumn`, `CopyPools`, the schema-hash layout comment in `ParameterFile.cpp`; `ParamBinding` `Kind` enum and `Resolve` coverage loop; `ParamCommandHelper` Enum/Bool branches; run `dia check deps` and `dia check arch` and record the baseline so AC 18 can be compared | Report only | Not Started | haiku | Also confirm the test folders (`Dia/Tests/DiaTests/DiaAttribute`, `DiaUtilityAI`, `DiaValueSchema`) and the project names for `dia docs vcxproj-add`. If a Dia module needs an edit not in the spec's Files Touched, mark Blocked and stop |
| 1 | Scaffold: tests `Dia/Tests/DiaTests/DiaMaths/TestResponseCurveBell.cpp`, `Dia/Tests/DiaTests/DiaValueSchema/TestValueSchemaCurve.cpp`, `Dia/Tests/DiaTests/DiaAttribute/TestDiaAttributeCurveKind.cpp`, `TestDiaAttributeCurveBinding.cpp`, `Dia/DiaAttribute/CurveShapeTable.h`, `Cluiche/CoW/Tests/WorldSimKit/TestParamCommandCurve.cpp`; register with `dia docs vcxproj-add DiaAttribute`, `DiaTests`, `CoWTests` (+ filters) | Project compiles (build only) | Not Started | haiku | Mechanical. Empty fixtures and `TEST` stubs that fail with `FAIL() << "RED"` are not allowed (hollow tests); leave the files with only the includes until the TDD tasks fill them |
| 2 | Move `ResponseCurve` and `CurveShape` to `Dia::Maths` (`Dia/DiaMaths/Core/`): `git mv`, namespace and include change, vcxproj add/remove (DiaMaths, DiaUtilityAI, + filters), update every user from the task 0 list (ScorerDef.h, UtilitySet.cpp, UtilityTestHelpers.h, tests, visual debugger if listed); delete the old header, no forwarding header | AC 3, 4: grep gate for the old path and `Dia::UtilityAI::ResponseCurve` returns nothing; `--layer dia --filter="ResponseCurve*:Utility*:UtilityAIVisualDebugger*" --shards 2` green with the same test count as before the move | Not Started | sonnet | Behaviour-preserving: no new code, no new tests, no test edits beyond include/namespace spelling. Record the before/after test counts in the notes. Commit alone. If any user is outside the task 0 list or outside Files Touched, mark Blocked and ask |
| 3 | DiaMaths and module docs for the move: `dia.maths` module doc (summary, public API), `dia.diautilityai` (drop `ResponseCurve.h`, add `dia.maths`), run `dia docs registry`, `dia check deps`, `dia check arch` | Both checks clean against the task 0 baseline; DiaUtilityAI and DiaMaths suites still green | Not Started | haiku | Doc edits and check runs only. Part of the move commit series, before any bell work |
| 4 | RED then GREEN: `kBell` in `Dia::Maths::ResponseCurve` (`Evaluate`, `mWidth`, `FromParts`, getters) | AC 1: peak, symmetry, `centre ± width` about 0.6065, input clamp both ends, output range, invert; existing `ResponseCurve*` suites still green | Not Started | sonnet | `--layer dia --filter="ResponseCurve*" --shards 2` (includes the existing Extended suite; bell tests in the DiaMaths test folder). Prove RED with the quoted compile or assertion failure |
| 5 | RED then GREEN: `LoadFromJson` `"bell"` and the `FromParts` parity table over all seven shapes | AC 2: defaults 0.5/0.25, non-numeric takes default, `FromParts` equals `LoadFromJson` bit-for-bit at five inputs per shape, ordinals 0 to 5 unchanged (`static_assert` or explicit EXPECT_EQ on casts) | Not Started | sonnet | Commit separately from task 2 |
| 6 | RED then GREEN (C++): `ValueType::Curve`, `mDefaultCurve`, loader rules, query name, conformance fixtures with `expected.json` entries | AC 5: each failure names the entry; `good-curve` round-trips shape, members and invert into `ValueInfo`; existing `ValueSchema*` suites green (`TestValueInfoCopy`) | Not Started | sonnet | `--layer dia --filter="ValueSchema*" --shards 2`. Write the fixtures first so task 5 can reuse them |
| 7 | RED then GREEN (pytest): `schema_rules.py` `curve` type and `schema.bad-curve`; extend `test_validate_schema_rules.py`, `test_validate_schema_rules_edge.py`, `test_validate_schema_parity.py` | AC 6: one test per rejection case; C++ and CLI verdicts equal on every new fixture | Not Started | sonnet | Run only `test_validate_schema_rules*.py` and the parity file. Mirror the loader exactly (same ranges, same messages' key names) |
| 8 | RED then GREEN: `WriteDefaultsInPlace` for curve default objects | AC 7: byte-identical when unchanged; a changed curve changes only that entry's `default` object; neighbouring entries untouched | Not Started | sonnet | Extends `TestValueSchemaWriter.cpp` (existing file; do not create a near-duplicate) |
| 9 | RED then GREEN: `FromValueSchema` curve expansion (four columns, `curveRole`, curve table, `AttributeKind::Curve`, deep copy) and `ParameterFile::Load` of curve defaults | AC 8, 9, 10 (load half, constraint on `<key>.p`, shape/invert refused as operands) | Not Started | sonnet | `--layer dia --filter="DiaAttributeCurveKind*:DiaAttributeSchemaFromValueSchema*" --shards 2`. Add `MakeCurveSidecarText` to `AttributeTestHelpers.h` |
| 10 | RED then GREEN: `ApplyPack`, `Set`, `CheckSet`, `Reload` for curve keys (whole-object replace, canonicalisation, column-key refusal, per-column observer firing, atomicity by `memcmp`) | AC 11, 12, 13 | Not Started | sonnet | Atomic means base values byte-identical after a rejected call; test shape change leaves no stale `p` |
| 11 | RED then GREEN: `ToJson(Full|Diff)`, `Hash()`, `SchemaHash()` curve handling, pinned literal hash, save round trip, committed `Diff` pack fixture | AC 14, 15, 16 | Not Started | sonnet | One pack fixture under `Conformance/data/` validated by the CLI (run `pytest` parity). The pinned literal is the cross-process check |
| 12 | RED then GREEN: `ParamBinding::BindCurve`, `Resolve` coverage and kind mismatch, `Snapshot` by index with counting `operator new` hook | AC 17 (includes: bound curve equals `LoadFromJson` of the default object for all seven shapes; shape column ids equal `CurveShape` order by static check) | Not Started | sonnet | Mirror `TestDiaAttributeParamBinding.cpp`'s allocation-hook pattern. `--filter="DiaAttributeCurveBinding*"` |
| 13 | RED then GREEN (**CoW**): `ParamCommandHelper` get, list, set, `save_defaults` for curve entries | AC 18 | Not Started | sonnet | `--layer cow --filter="ParamCommandCurve*:ParamCommandHelper*" --shards 2`. The one CoW file in this feature; no Draoi edit |
| 14 | Docs: update `dia.attribute.architecture.module.md` (responsibilities, public API, add `dia.maths` dependency), run `dia docs registry`; `dia check deps`, `dia check arch` | AC 19: both clean against the task 0 baseline; no DiaAttribute include of DiaUtilityAI | Not Started | haiku | Doc edits and check runs only (the DiaMaths and DiaUtilityAI docs were done in task 3). Do not edit the spec |
| 15 | Exhaustive test pass: gap audit of AC 1 to 19 against test names, then edge cases: bell width at the 0.001 floor and 1.0, centre at 0 and 1, NaN/Inf member, `-0.0` member, `invert` as 0/1 numbers, pack naming a curve key with a scalar, a pack naming `<key>.p`, reload that removes a curve with a modifier on `<key>.p`, two curves in one sidecar, a curve beside a map, 64-attribute bridge limit (`kMaxBridgedAttributesPerSet`) with curve columns | Gap list in notes; added tests green | Not Started | sonnet | No mutation checks. Check `AttributeAccessorBridge` exposes the four columns as floats without a crash (64-slot limit) and record the behaviour |
| 16 | Observation Opportunity Scan over every touched file (including the moved ResponseCurve) across the five DiaObservation pillars (logs, traces, profiling, metrics, health); implement High findings as `chore(DiaAttribute): observation instrumentation` | Findings in notes (Low as suggestions) | Not Started | sonnet | Expected: a `DIA_LOG_WARNING` per dropped curve in a pack is already a `ParamWarning` (no extra log); `DIA_PROFILE_SCOPE` around `Snapshot` is Low (hot loop, header-only) |
| 17 | Scoped verification: `dia run googletest --layer dia --filter="ResponseCurve*:Utility*:UtilityAIVisualDebugger*:ValueSchema*:DiaAttribute*" --shards 2`; `dia run googletest --layer cow --filter="ParamCommand*" --shards 2`; `pytest` `Dia/DiaCLI/tests/test_validate_schema*.py`; `dia check deps`; `dia check arch`; `dia docs precommit` | Pass/fail and failing names only; AC 1 to 19 | Not Started | sonnet | Report only pass/fail and errors. No full suite (once at stack close-out) |
| 18 | Close-out: `dia docs plan` rows to Done with notes; `dia docs spec-done docs/specs/applications/dia/systems/diaattribute/curve-kind.md`; add the feature row to `diaattribute.md` and the system plan if absent; tell the Ecology Feature 1 plan this is Done | Spec Done, plan header updated | Not Started | haiku | **Do not run until every row above is Done.** Each remaining gap ends as fix-now, promote to a backlog row, or drop (CLAUDE.md "Gaps and Loose Ends") |

### AC to task coverage

| AC | Task(s) |
|----|---------|
| 1 Bell maths | 4 |
| 2 JSON and `FromParts` parity | 5 |
| 3, 4 Move, users compile, tests unchanged | 2, 3 |
| 5 Sidecar rules (C++) | 6 |
| 6 CLI parity | 7 |
| 7 Default writer | 8 |
| 8, 9 Columns, canonical form | 9 |
| 10 Load and constraints | 9 |
| 11 Pack | 10 |
| 12 Set, CheckSet | 10 |
| 13 Reload | 10 |
| 14 ToJson round trip | 11 |
| 15 Hash, SchemaHash | 11 |
| 16 Save | 11 |
| 17 ParamBinding | 12 |
| 18 Command path | 13 |
| 19 Layering | 3, 14, 17 |
| Gap audit, observability, verification | 15, 16, 17 |
