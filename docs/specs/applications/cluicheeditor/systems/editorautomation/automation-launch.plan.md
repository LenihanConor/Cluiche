**Spec:** @docs/specs/applications/cluicheeditor/systems/editorautomation/automation-launch.md
**Status:** In Progress

Unblocks gateway plan task 7 (editor-command-gateway.plan.md).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | `dia launch`: add `cluicheeditor` to `AUTOMATION_TARGETS`; options `--gateway-port`, `--devtools-port`, `--cef-cache` passed only with `--automation` and only to targets that accept them (others: clear error, exit 2) | pytest on argument building, no launch (AC7, AC9) | Done | sonnet | 89 pytest pass; dia run not forwarded (not needed) |
| 2 | `EditorLaunchOptions` parser in `Cluiche/CluicheEditor/ApplicationFlow/`: `--automation`, `--gateway-port`, `--devtools-port`, `--cef-cache`, `--project`, bare `.cluicheproj`; read `GetCommandLineW()` once; `EditorModelModule` and `EditorGatewayModule` use it (existing gateway arg tests stay green) | RED-GREEN: parse tests over argv arrays (defaults, ignored-without-automation, invalid ports) | Done | sonnet | RED proven; 46 EditorGateway/Launch/Model tests pass; editor compiles. Gateway reads options via EditorLaunchOptions::Get() |
| 3 | `CEFUISystem::Initialize`: use `SetRemoteDebuggingPort` value in every configuration; no port set keeps Debug 9222 / Release off. `EditorViewModule` passes devtools port and cache dir from options before `Initialize` | RED-GREEN where testable (port decision as a pure helper); editor builds Debug+Release | Done | sonnet | RED proven; 5 CEFDevToolsPort tests pass; editor compiles Debug+Release. Port/cache passed via EditorUISystemConfig |
| 4 | Isolation: under `--automation` the editor neither reads nor writes `.memory.json` / saved layout; starts with built-in plug-ins plus `--project` | RED-GREEN: with automation, no read and no write of the state file (AC6) | Pending | sonnet | |
| 5 | Readiness line: once gateway is listening and CEF main page loaded, print one `DIA_READY {...}` line (flushed, exactly once, automation only); start-up failure prints `DIA_FAILED` and exits non-zero. Pure JSON-line builder unit tested | RED-GREEN: line builder; AC1, AC8 via task 6 | Pending | sonnet | ODQ 1: stdout from GUI app; fall back to `--ready-file` only if unreliable |
| 6 | pytest E2E over `dia launch cluicheeditor --automation`: DIA_READY once with ports matching, `/json` lists pages, `DiaClient` connects (AC1, AC2, AC3 Release, AC5 two editors, AC6 memory byte-identical, AC8) | AC1-AC6, AC8 | Pending | sonnet | Then unblock gateway task 7 |
| 7 | Gap audit and edge tests (exhaustive pass) | `/gen-tests` audit | Pending | sonnet | |
