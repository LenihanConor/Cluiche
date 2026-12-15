# Feature Spec: Automation Launch and DevTools Switch

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** Done (2026-12-13, user)

## Summary

`dia launch cluicheeditor --automation` starts the editor ready to be tested. The editor:

- turns on its command gateway (Feature 1) and CEF DevTools, on ports the caller chooses;
- uses a throwaway CEF cache and does not touch the user's saved editor state;
- prints one readiness line, which says where to connect, once everything is up.

All of this is in every build configuration and only when `--automation` is passed.

## Problem

- The editor parses one flag, `--project=<path>` (`EditorModelModule::ParseCommandLine`).
- CEF DevTools is on only in Debug, at a fixed 9222 (`CEFUISystem.cpp`, `#ifdef _DEBUG`). `SetRemoteDebuggingPort` and `SetCachePath` exist, but nothing calls them.
- Nothing prints a readiness signal, so a test can only poll and guess.
- `dia launch` accepts `--automation` for `cluichetest` only (`AUTOMATION_TARGETS`).
- An automation run would read and overwrite the user's `.memory.json` (last project, open plug-ins, layout). Runs would then start differently each time and clobber the user's setup.

## Design

### Editor command line

One parser, `EditorLaunchOptions`, reads `GetCommandLineW()` once at start-up. It lives in `Cluiche/CluicheEditor/ApplicationFlow/` and holds every flag below. `--project` and the bare `.cluicheproj` argument move into it unchanged. Feature 1 adds `--automation` and `--gateway-port` here, and this feature adds the rest.

| Flag | Effect | Default |
|---|---|---|
| `--automation` | Enables the gateway, DevTools, isolation and the readiness line | off |
| `--gateway-port=<n>` | Gateway port (Feature 1) | 9003 |
| `--devtools-port=<n>` | CEF remote debugging port | 9222 |
| `--cef-cache=<dir>` | CEF cache folder for this run | `.cef_cache` beside the exe (today's behaviour) |
| `--ready-file=<path>` | Also write the readiness line to this file. This is the channel a harness uses (see Resolved Design Decisions) | off |

The ports and the cache flag are ignored without `--automation`. Without the flag, Debug keeps today's DevTools-on-9222 behaviour and Release keeps it off.

### DevTools in every configuration

`CEFUISystem::Initialize` uses the port from `SetRemoteDebuggingPort` when one was set, in every configuration. When none was set it keeps today's split: 9222 in Debug, off in Release. This changes behaviour in an existing DiaUICEF file only. `EditorViewModule` passes the port and cache folder from `EditorLaunchOptions` before `Initialize`.

### Isolation (automation runs leave no trace)

Under `--automation` the editor neither reads nor writes `.memory.json` or the saved layout. It starts with the built-in plug-ins plus the `--project` given, if any. A journey that needs a starting layout opens it explicitly through actions.

### Readiness line

Once the gateway is listening and the CEF main page has finished loading, the editor prints one line to stdout and flushes it:

```
DIA_READY {"app":"CluicheEditor","pid":1234,"gateway_port":9003,"devtools_port":9222,"session":"20261213-101500-ab12cd34"}
```

It prints the line exactly once, and only under `--automation`. If start-up fails, it prints `DIA_FAILED {"app":"CluicheEditor","reason":"..."}` instead and exits non-zero. The line goes to every registered readiness sink: stdout always, plus a file with `--ready-file`. Milestones (gateway listening, `shell_ready`, line printed, sink write failures) and the full failure reason go to the session log through `DIA_LOG_*`, so a failed run can be diagnosed afterwards. `EditorReadinessModule` owns this; the pure line builders, sinks and once-only reporter live in `EditorReadiness.h`. The `DIA_READY` prefix is app-neutral so games can adopt it later. Games are out of scope here and keep using connect-retry.

### `dia launch`

- Add `cluicheeditor` to `AUTOMATION_TARGETS`.
- Add the options `--gateway-port`, `--devtools-port` and `--cef-cache`. They are passed through only with `--automation`, and only to targets that accept them; other targets get a clear error.
- Add `--ready-file`, same rules as the other editor options. The harness reads the readiness line from that file, not from stdout.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | `dia launch cluicheeditor --automation --gateway-port=19003 --devtools-port=19222 --cef-cache=<tmp> --ready-file=<tmp>` writes exactly one `DIA_READY` line, to the ready file, whose ports match the flags |
| AC2 | After `DIA_READY`, `http://127.0.0.1:19222/json` lists the editor's pages, and `DiaClient(port=19003)` connects with no retry needed |
| AC3 | AC1 and AC2 hold in a **Release** build |
| AC4 | Without `--automation`, Release has DevTools off and Debug has DevTools on 9222, as today; no `DIA_READY` line is printed |
| AC5 | Two editors launched with `--automation` on different ports and cache folders run side by side |
| AC6 | An automation run leaves `.memory.json` and the saved layout byte-identical |
| AC7 | `dia launch cluichetest --gateway-port=1` fails with a clear message (option not supported for this target) |
| AC8 | A start-up failure under `--automation` prints `DIA_FAILED` and exits non-zero |
| AC9 | DiaCLI pytest covers the argument building for the new options (no launch needed) |
| AC10 | A start-up failure under `--automation` leaves its full reason in the session log, not only in the `DIA_FAILED` line |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| EAU-002 localhost-only, off without `--automation` | Every new switch needs `--automation`; CEF DevTools binds localhost |
| EAU-005 port scheme | Fixed defaults for humans; the harness passes free ports and reads them back from `DIA_READY` |
| CLAUDE.md: always go through `dia launch` | The harness never starts `CluicheEditor.exe` directly |

## Resolved Design Decisions

1. **Readiness goes to a file, stdout is best effort (resolved by the task 6 E2E).** The editor is a Windows-subsystem exe. Run through `dia launch` (a Python `subprocess` call that does not redirect the child), it has no valid standard-output handle, so the `DIA_READY` line written to stdout is lost; the editor logs the failed sink write. The line therefore also goes to a second sink, `--ready-file=<path>`, which the harness polls. Stdout stays as a sink for a parent that redirects it. Readiness is a set of sinks (`IReadinessSink`), so another channel can be added without changing the reporter.
2. **Exit code through the application, not a global.** `IApplicationControl::RequestShutdown(int exitCode)` and `Application::GetExitCode()` (first request wins); `EditorReadinessModule` fails start-up with code 1 and `Main.cpp` returns it.
