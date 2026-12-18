# Feature Spec: DiaAttribute Curve Kind

**Parent:** @docs/specs/applications/dia/systems/diaattribute/diaattribute.md
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** DraoiHexWorldEcology readiness audit decision U2 (@docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md); Parameter Files @docs/specs/applications/dia/systems/diaattribute/parameter-files.md (the machinery this extends). No GDD section: this is engine capability.
**Depends on:** DiaAttribute Parameter Files (Done: `ParameterFile`, `ParamBinding`, sidecar `kind: parameter` entries); `ResponseCurve` (today `Dia::UtilityAI::ResponseCurve`, `Dia/DiaUtilityAI/ResponseCurve.h`, built), which this feature moves to DiaMaths.

## Summary

Adds a value kind **`curve`** to DiaValueSchema sidecars and DiaAttribute parameter files: one entry holds the definition of a response curve (shape, shape parameters, invert) that is validated, defaulted, packed, hashed, saved, set by key and bound into a plain struct, exactly like a float. `ResponseCurve` first **moves down from DiaUtilityAI to DiaMaths** (`Dia::Maths::ResponseCurve`) so DiaAttribute can use the real class, and gains a new **bell** shape (`kBell`: centre and width).

Why: DraoiHexWorldEcology authors its fit terms (water fit, temperature fit, drought fit, health terms) as curves in its parameter sidecar. Sidecar values can only be float, int, bool or enum today, and `ResponseCurve` has no bell. Without this, the curves would be unvalidated JSON blobs that miss the tuning, pack, hash and save paths every other parameter has.

```
sidecar:   "water_fit": { type: curve, default: {shape: bell, centre: 0.6, width: 0.2} }
               |
               v  FromValueSchema: one entry -> four storage columns
   water_fit.shape (enum) | water_fit.p (float) | water_fit.w (float) | water_fit.invert (bool)
               |                                    (hash, pack, save, observers: unchanged machinery)
               v  ParamBinding::BindCurve
   struct Params { Dia::Maths::ResponseCurve waterFit; }  ->  Evaluate(x)
```

## Goals

1. A sidecar entry `type: "curve"` with a required object `default` defines a curve parameter. Shape and parameters are validated at load, in C++ and in `dia validate schema`, with the same verdict.
2. Curves are settable by key (whole curve), packable (sparse packs), reloadable, hashed (`Hash()`, `SchemaHash()`), saved with the attribute set, and written back by `ToJson(Full|Diff)` and `WriteDefaultsInPlace`.
3. `ParamBinding<T>::BindCurve` copies a curve into a `Dia::Maths::ResponseCurve` member with no allocation and no hash lookup, so a bound member is evaluable with no JSON on the hot path.
4. `ResponseCurve` moves to DiaMaths (one class, one parser) and gains `kBell`; every current user (DiaUtilityAI, its tests and test helpers) compiles against the new header with unchanged behaviour.
5. DiaAttribute depends on DiaMaths, never on DiaUtilityAI (layer rule, see Design "Layer placement").

## Non-Goals

- **Curve editing UI** (a curve plot widget, drag handles). The params command path and HexWorldEditor tuning panels use the same set-by-key; a plot is a later editor feature.
- **Piecewise-linear or spline curves** (point lists). One of the seven built-in shapes only.
- **Changing the existing six shapes' maths or JSON.** The move is verbatim apart from namespace and include path. `ResponseCurve::LoadFromJson` keeps its current behaviour for them, including its lenient fallback to linear for an unknown shape (the sidecar path is strict; `LoadFromJson` is not).
- **Curve-level modifiers** (`AddModifier` on a whole curve). Modifiers stay per storage column (see Design).
- **Curves as map values** (a per-biome curve). A map `valueType` of `curve` is refused by the loader.

## Design

### Shapes and parameters

The shape ids are the existing `LoadFromJson` ids plus `bell`. Member names in a curve **object** are shape-specific (they match `ResponseCurve::LoadFromJson`); storage columns are generic.

| Shape (`shape` id) | Object members (besides `shape`, `invert`) | Column `p` | Column `w` | Range (strict) | Default |
|---|---|---|---|---|---|
| `linear` | none | 0 | 0 | | |
| `quadratic` | `exponent` | exponent | 0 | (0, 16] | 2.0 |
| `exponential` | `k` | k | 0 | [-20, 20] | 4.0 |
| `logistic` | `steepness` | steepness | 0 | [0, 100] | 10.0 |
| `sine` | none | 0 | 0 | | |
| `step` | `threshold` | threshold | 0 | [0, 1] | 0.5 |
| `bell` (new) | `centre`, `width` | centre | width | centre [0, 1]; width [0.001, 1] | 0.5, 0.25 |

`invert` is a bool on every shape (default false). A member that does not belong to the shape (`exponent` on `bell`) fails in strict paths and is dropped with a warning in packs. Unused columns hold exactly 0.0 (canonical form), so equal curves hash equal.

**Bell:** `out = exp(-0.5 * ((x - centre) / width)^2)`, input clamped to [0, 1] like every shape, `invert` then clamps the output to [0, 1]. Peak 1.0 at the centre; `centre ± width` gives about 0.6065. `width` is a standard deviation in input units.

### Sidecar entry

```json
{ "key": "fit.water", "kind": "parameter", "type": "curve", "label": "Water fit",
  "description": "Producer growth against water / water_optimum.",
  "default": { "shape": "bell", "centre": 0.6, "width": 0.2 } }
```

- `default` is **required** and must be an object with a `shape`; missing parameters take the shape's defaults, so `{ "shape": "quadratic" }` is exponent 2.0.
- `min`, `max`, `bands`, `unit` and `valueType` are not allowed on a curve entry (loader failure naming the entry). A `map` entry with `valueType: curve` fails.
- `ValueType::Curve` is appended to the enum (existing numeric values do not move). The default is kept on `ValueInfo` as a parsed `Json::Value mDefaultCurve` (the header already holds `Json::Value mUi`).
- CLI: `schema_rules.py` accepts `curve` in `TYPES`, rejects the forbidden fields, and adds rule **`schema.bad-curve`** (unknown shape, member not valid for the shape, out of range, missing default, curve as a map value type). Same checks as the loader, mirrored, with shared conformance fixtures (`bad-curve-*`, `good-curve`).

### Storage: one entry, four columns

`AttributeSchema::FromValueSchema` expands a curve entry into four attribute definitions in this order, using the existing storage (`float` per slot), so base values, modifiers, observers, hash and save need no change:

| Column | Key | Kind | Range |
|---|---|---|---|
| shape | `<key>.shape` | Enum (ids `linear`, `quadratic`, `exponential`, `logistic`, `sine`, `step`, `bell`, in `CurveShape` order) | |
| param | `<key>.p` | Float | [-20, 100] (the widest shape range) |
| width | `<key>.w` | Float | [0, 1] |
| invert | `<key>.invert` | Bool | |

`AttributeDefinition` gains `uint8_t curveRole` (`0` none, `1` shape, `2` param, `3` width, `4` invert). `AttributeSchema` gains a curve-entry table: `GetCurveCount()`, `GetCurve(i)` returning `{ StringCRC key; String128 fullKey; uint32_t firstIndex; }`, and `FindCurve(StringCRC key)` (null if absent). `AttributeKind` gains `Curve`; it is the kind of a **curve entry** (used by `ParamBinding` kind checks and command output) and is never the kind of a stored column, so the kind-aware modifier rules (Add and Multiply only on float and int) are unchanged. A modifier on `<key>.p` or `<key>.w` is legal as for any float; a modifier on the shape or invert column is an Override of an ordinal or a bool, as for enum and bool columns.

A constraint operand may name `<key>.p` or `<key>.w` (numeric columns). The shape and invert columns are enum and bool and stay refused as constraint operands, as today.

### Merge, set, pack, ToJson

One curve is validated **as a whole**, never column by column.

| Path | Behaviour |
|---|---|
| `Load` | The entry default is built into the four column defaults; a fault names the entry key. |
| `ApplyPack` (lenient, atomic) | `"fit.water": { ...curve object... }`. The object **replaces** the whole curve: it must carry `shape`; members not given take the shape's defaults, not the current base values. A non-object, a missing or unknown `shape`, a member not valid for the shape, an out-of-range member: the whole entry is dropped with one warning naming the key (the other keys of the pack still apply). A numeric range violation clamps with a warning (like a float), a structural fault drops. |
| `Set(key, value)` (strict, atomic) | `key` is the **curve key**, `value` a curve object, same rules as a pack, any fault returns false and changes nothing. `OnAttributeChanged` fires once per changed column (not at all if the whole curve is unchanged). A column key (`fit.water.p`) is refused with the reason "set the curve key". |
| `CheckSet(key, value, err)` (new, const) | The same validation without applying; used by the command path to reject before queuing a mutation. |
| `Reload` | Defaults plus packs, identical to a fresh `Load` plus `ApplyPack`. |
| `ToJson(Full)` | The curve as one object with shape-specific member names, `invert` always present. |
| `ToJson(Diff)` | The whole object when any of its four columns differs from the default (bit comparison), else nothing, so a diff is a valid pack. |
| `Hash()` | Unchanged algorithm; the four columns are ordinary values in schema order. |
| `SchemaHash()` | The curve entry contributes its key, a `curve` tag byte and the canonical default (shape ordinal, `p`, `w`, `invert`). Label, description and hint stay excluded. |

**JSON shape recommendation: whole curve as one object.** It is atomic (a curve is never half-set), self-describing in packs and `params get`, matches `ResponseCurve::LoadFromJson`, and is one hash-stable unit. The sub-key alternative (`fit.water.p`) is Open Design Question 1.

### ParamBinding

```cpp
// ParamBinding<T>:  void BindCurve(Dia::Core::StringCRC key, Dia::Maths::ResponseCurve T::* m);
```

`Resolve` maps the curve key to the four column indices once. Coverage: an unbound curve entry is reported **once, by the curve key** in `unboundParameters` (not as four columns); a binding to a key that is not a curve entry is a `kindMismatches` entry; a `BindCurve` of a missing key goes to `bindingsWithoutEntry`. `Snapshot` reads the four resolved values by index (modifiers included) and assigns `ResponseCurve::FromParts(shape, p, w, invert)` to the member; no allocation, no `StringCRC` lookup (`FromParts` is plain member assignment).

### ResponseCurve: move to DiaMaths, add bell

`ResponseCurve` and `CurveShape` move from `Dia/DiaUtilityAI/ResponseCurve.h/.cpp` (`Dia::UtilityAI`) to **`Dia/DiaMaths/Core/ResponseCurve.h/.cpp` (`Dia::Maths`)**, beside `Easing.h` and `Interpolation.h`, include path `<DiaMaths/Core/ResponseCurve.h>`. It needs only DiaCore's Json header (DiaMaths already depends on DiaCore). The move is verbatim except namespace and include; behaviour of the six existing shapes and `LoadFromJson` is unchanged.

```cpp
namespace Dia::Maths {
    enum class CurveShape { kLinear, kQuadratic, kExponential, kLogistic, kSine, kStep, kBell };   // kBell appended: ordinals 0..5 unchanged
    // ResponseCurve additions:
    static ResponseCurve FromParts(CurveShape shape, float p, float w, bool invert);               // no JSON
    float GetParam() const;  float GetWidth() const;  bool GetInvert() const;                      // column read-back
}
```

`LoadFromJson` accepts `"shape": "bell"` with `centre` and `width` (defaults 0.5 and 0.25; a non-numeric member takes the default, as the other shapes do). `FromParts` clamps `w` to at least 0.001 for bell and zeroes unused members. The default constructor and the six existing shapes are unchanged, including the existing tests.

**No forwarding header.** `Dia/DiaUtilityAI/ResponseCurve.h` is deleted and every include changes at once (a forwarding alias would leave two spellings of one class and hide stale users). The inventory (Plan task 0) lists every user; the known set is `ScorerDef.h`, `UtilitySet.cpp`, `Testing/UtilityTestHelpers.h`, `DiaUtilityAI.vcxproj` (+ filters), and the `TestResponseCurve*.cpp`, `TestUtilityIntegration.cpp`, `TestUtilityTestHelpers.cpp` tests; DiaUtilityAI code and tests that name `ResponseCurve` unqualified get `using Dia::Maths::ResponseCurve;` where needed, or the qualified name. The DiaUtilityAIVisualDebugger is re-checked in the inventory (no current `ResponseCurve` reference found).

DiaAttribute's strict curve parser (`CurveShapeTable.h` table) validates sidecar objects; at the storage boundary it hands the four canonical columns to `ResponseCurve::FromParts`. The shape column's enum order equals `Dia::Maths::CurveShape`, pinned by a static check in the DiaAttribute tests (one class, so no second parser and no parity suite).

### Layer placement

`check_layer_violation` (`Dia/DiaCLI/dia_cli/commands/check/arch_layer_rules.py`) forbids upward dependencies. DiaAttribute is `assets/core` (level 2, `Dia/DiaAttribute/Docs/dia.attribute.architecture.module.md`); DiaMaths is `foundation/maths` (level 1, `Dia/DiaMaths/Docs/dia.maths.architecture.module.md`); DiaUtilityAI is `domain/gameplay/core` (level 3). DiaAttribute -> DiaMaths and DiaUtilityAI -> DiaMaths both point down and are legal; DiaAttribute -> DiaUtilityAI would be upward and is not added. The module docs record the new dependencies (`dia.attribute`: add `dia.maths`; `dia.diautilityai`: add `dia.maths`; the DiaMaths doc gains `ResponseCurve` in its summary and public API), then `dia docs registry` regenerates the registry.

### Edge cases

- **Shape change by pack.** A pack that sets `bell` over a base `quadratic` curve replaces all four columns; stale `p` from the old shape never leaks (unused columns are written 0).
- **Equal curves, different spelling.** `{ "shape": "quadratic" }` and `{ "shape": "quadratic", "exponent": 2.0, "invert": false }` produce identical columns and hash.
- **`-0.0` and NaN.** A NaN member fails strict and drops lenient; `-0.0` normalises to `+0.0` before storage.
- **Default violates a constraint** on `<key>.p`: the load fails naming both keys, as for floats.
- **Reload that removes a curve entry.** Modifiers on its columns are dropped with one warning per attribute, as the existing Reload rule says.

## Public API

```cpp
namespace Dia::Attribute {
    enum class AttributeKind : uint8_t { Float, Int, Bool, Enum, Curve };          // Curve: entry kind, never a column kind

    struct CurveEntry { Dia::Core::StringCRC key; Dia::Core::Containers::String128 fullKey; uint32_t firstIndex = 0; };
    // AttributeSchema:
    unsigned int        GetCurveCount() const;
    const CurveEntry&   GetCurve(unsigned int i) const;
    const CurveEntry*   FindCurve(Dia::Core::StringCRC key) const;
    // AttributeDefinition: uint8_t curveRole = 0;

    // ParameterFile (existing Set/ApplyPack/ToJson/Hash gain curve handling):
    bool CheckSet(Dia::Core::StringCRC key, const Json::Value& value, ParamError& err) const;
    bool GetCurve(Dia::Core::StringCRC key, Dia::Maths::ResponseCurve& out) const; // base values, modifiers excluded
    Json::Value CurveToJson(const Dia::Maths::ResponseCurve& c) const;             // shape-specific member names
    // ParamBinding<T>:
    void BindCurve(Dia::Core::StringCRC key, Dia::Maths::ResponseCurve T::* m);
}
namespace Dia::Maths {
    // ResponseCurve and CurveShape (moved from Dia::UtilityAI); kBell, FromParts, GetParam, GetWidth, GetInvert as above.
}
```

Signatures are indicative; names follow the built `ParameterFile` and `ParamBinding` style.

## Acceptance Criteria

**ResponseCurve move and bell (DiaMaths)**
1. `kBell` evaluates `exp(-0.5 * ((x - centre) / width)^2)`: 1.0 at the centre, symmetric, about 0.6065 at `centre ± width`, input clamped to [0, 1] (x = -5 equals x = 0, x = 7 equals x = 1), output in [0, 1], `invert` gives `1 - value`.
2. `LoadFromJson` reads `"bell"` with `centre` and `width` (defaults 0.5 and 0.25); `FromParts` for each of the seven shapes gives the same `Evaluate` result (bit-equal over 0, 0.25, 0.5, 0.75, 1) as `LoadFromJson` of the equivalent object. `kBell` is ordinal 6; ordinals 0 to 5 and every existing `TestResponseCurve*` result are unchanged.
3. Move: `ResponseCurve` and `CurveShape` live in `Dia::Maths` (`Dia/DiaMaths/Core/ResponseCurve.h/.cpp`); `Dia/DiaUtilityAI/ResponseCurve.h/.cpp` no longer exist (no forwarding header) and nothing under `Dia/` or `Cluiche/` includes the old path or names `Dia::UtilityAI::ResponseCurve` or `Dia::UtilityAI::CurveShape` (grep returns no match outside docs history).
4. Every former user compiles (DiaUtilityAI sources and `Testing/UtilityTestHelpers.h`, DiaUtilityAIVisualDebugger, any Draoi or CoW code). The existing UtilityAI and visual debugger tests pass unchanged apart from include and namespace spelling: same test names, same expectations, same test count as before the move.

**Sidecar and CLI**
5. A `type: curve` entry loads: object `default` required; unknown shape, a member not valid for the shape, an out-of-range member, a missing `default`, a non-object `default`, `min`/`max`/`bands`/`unit` on the entry, and `valueType: curve` on a map each fail with a failure naming the entry.
6. `dia validate schema` reports `schema.bad-curve` for exactly the cases of AC 5; every new conformance fixture gets the same verdict from C++ and the CLI (parity test).
7. `WriteDefaultsInPlace` rewrites only the curve entry's `default` object token for a changed curve and is byte-identical when nothing changed.

**Schema and columns**
8. `FromValueSchema` expands each curve entry into the four columns in the order shape, p, w, invert, with keys `<key>.shape|.p|.w|.invert`, kinds Enum/Float/Float/Bool and `curveRole` 1 to 4; `GetCurveCount`/`FindCurve` report the entry; `GetAttributeCount` counts the columns; the shape column's enum ids equal `Dia::Maths::CurveShape` names and order (static check).
9. Unused columns of a shape hold exactly 0.0; `{ "shape": "quadratic" }` and its fully spelled form give identical column values.

**ParameterFile**
10. `Load` builds the curve defaults; a fault in the default names the entry. A constraint on `<key>.p` is checked on defaults, merge and set; shape and invert columns are refused as constraint operands.
11. `ApplyPack`: a curve object replaces the whole curve (members not given take shape defaults); a structural fault (non-object, missing or unknown `shape`, member not valid for the shape) drops the entry with one warning naming the key and the rest of the pack applies; a numeric member out of range clamps with a warning; a rejected pack leaves base values byte-identical (`memcmp`).
12. `Set(curveKey, object)` is strict and atomic: invalid input returns false, changes and fires nothing, and names the key; a valid change fires `OnAttributeChanged` once per changed column and nothing when the curve is unchanged. `Set` of a column key is refused with a reason naming the curve key. `CheckSet` returns the same verdicts without applying.
13. `Reload` equals a fresh `Load` plus the same `ApplyPack` calls; `Set` values are discarded; modifiers on surviving columns are kept.
14. `ToJson(Full)` writes each curve as one object with shape-specific member names; `ToJson(Diff)` writes the whole object only for a changed curve; `ApplyPack(ToJson(Diff))` over a fresh `Load` reproduces every base value bit for bit; one `Diff` output is committed as a pack fixture the CLI validates.
15. `Hash()` changes when any of a curve's four columns changes (including a shape change with equal `p`) and is stable across two loads and a pinned literal; `SchemaHash()` changes when a curve default or shape changes and not when a label or description changes.
16. The attribute set's save round trip restores a curve's four columns, modifiers and `Hash()`.

**ParamBinding**
17. `BindCurve` snapshots the four resolved values (a modifier on `<key>.p` included) into a `Dia::Maths::ResponseCurve` member (via `FromParts`) with zero allocations and no by-key lookup, and each bound curve evaluates equal to `LoadFromJson` of the sidecar default object for every shape; `Resolve` reports an unbound curve entry once by curve key, a binding to a non-curve key as a kind mismatch and a missing key under `bindingsWithoutEntry`.

**Command path (CoW)**
18. `<prefix>.params get <curveKey>` returns the curve object; `list` shows a curve once with kind `curve`; `set` with a curve object applies it and with an invalid object returns an error naming the key and applies nothing; `set` on a column key is refused; `save_defaults` writes the changed curve default object into the sidecar through `WriteDefaultsInPlace`.

**Layering**
19. `dia check deps` and `dia check arch` are clean: no DiaAttribute include of any DiaUtilityAI header, the `dia.attribute`, `dia.diautilityai` and `dia.maths` module docs list their real dependencies, and the regenerated registry is committed-clean.

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Dia/DiaUtilityAI/ResponseCurve.h/.cpp` | Dia | **Deleted** (moved) |
| `Dia/DiaMaths/Core/ResponseCurve.h/.cpp`, `Dia/DiaMaths/DiaMaths.vcxproj` (+ filters) | Dia | Moved class in `Dia::Maths`; `kBell`, `FromParts`, getters, bell in `LoadFromJson` |
| `Dia/DiaMaths/Docs/dia.maths.architecture.module.md` | Dia | `ResponseCurve` in summary and public API |
| `Dia/DiaUtilityAI/ScorerDef.h`, `UtilitySet.cpp`, `Testing/UtilityTestHelpers.h`, `DiaUtilityAI.vcxproj` (+ filters) | Dia | New include and namespace; remove moved files from the project |
| `Dia/DiaUtilityAI/Docs/dia.diautilityai.architecture.module.md` | Dia | Drop `ResponseCurve.h` from public API, add `dia.maths` dependency, 7 shapes noted |
| `Dia/DiaUtilityAIVisualDebugger/` (re-checked in inventory; no reference found today) | Dia | Include change only if the inventory finds a user |
| `docs/reference/registry/module-registry.md` | Docs | Regenerated by `dia docs registry` |
| `Dia/DiaValueSchema/ValueInfo.h`, `ValueSchemaLoader.cpp`, `ValueSchemaQuery.cpp`, `ValueSchemaWriter.h/.cpp` | Dia | `ValueType::Curve`, `mDefaultCurve`, parse and validate, type name, default writer |
| `Dia/DiaValueSchema/Testing/Conformance/` | Dia | `good-curve`, `bad-curve-*` fixtures and `expected.json` entries (data, no vcxproj) |
| `Dia/DiaAttribute/AttributeSchema.h/.cpp`, `ParameterFile.h/.cpp`, `ParamBinding.h`, new `CurveShapeTable.h` | Dia | columns, curve table, merge/set/pack/ToJson/hash, `BindCurve` |
| `Dia/DiaAttribute/Docs/dia.attribute.architecture.module.md` | Dia | new responsibilities and API; add `dia.maths` to `dependent_modules` |
| `Dia/DiaCLI/dia_cli/commands/validate/schema_rules.py`, `data_rules.py` | Dia (CLI) | `curve` type, `schema.bad-curve` |
| `Dia/DiaCLI/tests/test_validate_schema_rules.py`, `test_validate_schema_rules_edge.py`, `test_validate_schema_parity.py` | Dia (CLI tests) | extend |
| `Cluiche/CoW/Shared/Debug/ParamCommandHelper.h/.cpp` | CoW | get/set/list/save_defaults for curve entries |
| `Dia/Tests/DiaTests/DiaUtilityAI/TestResponseCurve.cpp`, `TestResponseCurveExtended.cpp`, `TestUtilityIntegration.cpp`, `TestUtilityTestHelpers.cpp` | Tests | include and namespace spelling only (the move) |
| `Dia/Tests/DiaTests/DiaMaths/TestResponseCurveBell.cpp` | Tests | new |
| `Dia/Tests/DiaTests/DiaValueSchema/TestValueSchemaCurve.cpp` | Tests | new |
| `Dia/Tests/DiaTests/DiaAttribute/TestDiaAttributeCurveKind.cpp`, `TestDiaAttributeCurveBinding.cpp` | Tests | new |
| `Cluiche/CoW/Tests/WorldSimKit/TestParamCommandCurve.cpp` | Tests | new |
| `DiaTests.vcxproj`, `CoWTests.vcxproj` (+ filters), `DiaAttribute.vcxproj` | Via `dia docs vcxproj-add` |

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| AD-001 | Ask before Dia edits | This spec lists every Dia file it edits. **Not pre-approved**: the approval of this spec is the approval, nothing outside the Files Touched table is signed off |
| PD-001 | StringCRC for ids | Curve keys are `StringCRC`; shape ids are enum ids |
| PD-004 | No STL containers in public APIs | The curve table and shape table use plain members and Dia containers |
| Layer rule | No upward dependency (`dia check arch`) | DiaAttribute (level 2) depends on DiaMaths (level 1, downward, legal) and not on DiaUtilityAI (level 3); see Layer placement |
| U2 | Curves are a DiaAttribute value kind | The whole feature |
| U10 | `ResponseCurve` moves from DiaUtilityAI to DiaMaths instead of a `CurveDef` mirror with `FromParts` and a parity test | U10: user chose the move, 2026-12-18. See ResponseCurve: move to DiaMaths, add bell |

## Test Plan

| File | Suite | ACs | `--layer` |
|---|---|---|---|
| `TestResponseCurveBell.cpp` (DiaMaths folder) | `ResponseCurveBell*` | 1, 2 | dia |
| Existing `TestResponseCurve*.cpp`, UtilityAI suites, visual debugger tests; grep gate | `ResponseCurve*`, `Utility*`, `UtilityAIVisualDebugger*` | 3, 4 | dia |
| `TestValueSchemaCurve.cpp`, conformance parity (`TestValueSchemaConformance.cpp`) | `ValueSchemaCurve*`, `ValueSchemaConformance*` | 5, 6 (C++ half), 7 | dia |
| `test_validate_schema_*` (pytest) | | 5, 6 (CLI half) | n/a |
| `TestDiaAttributeCurveKind.cpp` | `DiaAttributeCurveKind*` | 8 to 16 | dia |
| `TestDiaAttributeCurveBinding.cpp` | `DiaAttributeCurveBinding*` | 17 | dia |
| `TestParamCommandCurve.cpp` | `ParamCommandCurve*` | 18 | cow |
| `dia check deps`, `dia check arch`, `dia docs registry` | | 19 | n/a |

## GDD differences

None.

## Open Design Questions

1. **Whole-curve object or sub-keys for `params set`?** Recommended and specified: the whole curve as one object (atomic, one hash unit, matches `LoadFromJson`). The alternative is to also allow `fit.water.p` and `fit.water.w` as settable keys, which gives a live slider per parameter in a tuning panel but lets a half-edited curve exist for a moment (for example `p` out of range for the current shape) and needs a per-column check against the current shape. If tuning panels want sliders, add column-level `Set` later; the columns already exist as ordinary attributes, so the change is a policy flip in `Set`, not a storage change.
2. **Strict ranges per shape.** The table's ranges (for example `width` [0.001, 1], `exponent` (0, 16]) are chosen to keep `Evaluate` finite. If a tuning need falls outside them (a narrower bell, a steeper logistic) the ranges widen in this table and the column ranges; no format change.

## Status

`Approved` (2026-12-18, user, batch approval U12; this approval covers the Dia code). DraoiHexWorldEcology Feature 1 (Data & Flow Graph) depends on it for its sidecar curve tasks. Plan: @docs/specs/applications/dia/systems/diaattribute/curve-kind.plan.md.
