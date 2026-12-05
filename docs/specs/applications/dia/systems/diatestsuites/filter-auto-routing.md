# Feature Spec: Filter Auto-Routing

**Parent:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md (Feature 5)
**Status:** `Approved` (2026-12-05)
**Depends on:** Feature 1. Only useful once Feature 2 has peeled at least one exe.

## Summary

`dia run googletest --filter=PATTERN` without `--layer` builds and runs only the exes that hold matching suites. A suite-to-exe index makes this possible. Today's habit (`--filter` only) then gets the compile saving without having to know where a suite lives. A known suite narrows the selection. Anything uncertain builds everything and refreshes the index, so routing never silently drops a test the user asked for by name.

## Design

### Index

- The index lives at `Cluiche/out/GoogleTests/suite-index.json`:

```json
{ "DraoiTests": { "exe_mtime": 1764900000, "suites": ["WeatherPipeline", "..."] }, "...": {} }
```

- **Refresh.** After any successful build of a suite, the CLI runs `<exe> --gtest_list_tests` and rewrites that suite's entry. Debug and Release share the index, since the suite names are the same.
- **Stale entries.** An entry whose `exe_mtime` is older than the exe on disk counts as missing.

### Routing (only when `--filter` is given and `--layer` is not)

1. Parse the filter the gtest way: `:`-separated positive patterns, then optional `-` negatives. Take each positive pattern's suite part (text before the first `.`, or the whole pattern if there is no `.`). Patterns starting with `*` or `?` count as unknown.
2. A positive pattern is **known** if it wildcard-matches at least one suite name in a fresh index entry.
3. If **every** positive pattern is known, select the union of suites whose entries match. Otherwise, or if there are no positive patterns or the index is missing, select all suites.
4. Always print one routing line before building, for example:
   - `routed: DraoiTests (index)`
   - `routed: all suites (unknown pattern 'NewThing*' — index refreshed after build)`
5. `--layer` always wins. With `--layer`, the index is not consulted for selection, but the filter still applies inside the selected exes.

### Known limitation (accepted 2026-12-05)

Suppose a pattern matches known suites in one exe, and a *new* suite matching the same pattern was added to a different exe since that exe's last build. That new suite is not run until that exe is rebuilt. The routing line makes this visible, and `--layer` or a full run is the override.

## Acceptance Criteria

1. With a fresh index, `--filter="WeatherPipeline*"` (a Draoi-only suite) builds and runs only `DraoiTests`, and prints `routed: DraoiTests (index)`.
2. A filter naming two suites in different exes (`A.*:B.*`) selects exactly those two exes.
3. A pattern matching no indexed suite selects all suites, prints the unknown pattern, and adds the suite to the index after the build if it now exists.
4. A missing or stale index, a negative-only filter and a leading-wildcard pattern each select all suites.
5. `--layer` given with `--filter` ignores the index for selection.
6. Index refresh runs after every successful suite build, including `--build-only`. Failures to list tests are logged and leave the old entry, and they never fail the command.
7. All of the above is proved by pytest with fake exes and a fixture index. One real check: a Draoi-only filter on the real tree builds no other exe (MSBuild log).

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Index | Write, refresh and check staleness of the index (`googletest_runner.py`). Pytest |
| 2 | Router | Filter parsing, known/unknown logic and the routing line. Pytest for AC 1-5 |
| 3 | Wiring and proof | Hook into `run`, `launch` and `test` selection. Real-tree check (AC 7) |

## Binding Decisions

| ID | Constraint |
|---|---|
| System goal 2 | No new flag. Routing is automatic and `--layer` overrides it |
| ODQ 3 decision (2026-12-05) | Narrow only on known suites. Unknown builds everything |

## Open Design Questions

_None._ The behaviour was decided in the system spec interview.
