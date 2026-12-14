# Feature Spec: Automation Launch and DevTools Switch

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** Approved (2026-12-13, user)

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

It prints the line exactly once, and only under `--automation`. If start-up fails, it prints `DIA_FAILED {"app":"CluicheEditor","reason":"..."}` instead and exits non-zero. The `DIA_READY` prefix is app-neutral so games can adopt it later. Games are out of scope here and keep using connect-retry.

### `dia launch`

- Add `cluicheeditor` to `AUTOMATION_TARGETS`.
- Add the options `--gateway-port`, `--devtools-port` and `--cef-cache`. They are passed through only with `--automation`, and only to targets that accept them; other targets get a clear error.
- stdout already flows through `dia launch`, so a caller that started `dia launch` reads the readiness line directly.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | `dia launch cluicheeditor --automation --gateway-port=19003 --devtools-port=19222 --cef-cache=<tmp>` prints exactly one `DIA_READY` line whose ports match the flags |
| AC2 | After `DIA_READY`, `http://127.0.0.1:19222/json` lists the editor's pages, and `DiaClient(port=19003)` connects with no retry needed |
| AC3 | AC1 and AC2 hold in a **Release** build |
| AC4 | Without `--automation`, Release has DevTools off and Debug has DevTools on 9222, as today; no `DIA_READY` line is printed |
| AC5 | Two editors launched with `--automation` on different ports and cache folders run side by side |
| AC6 | An automation run leaves `.memory.json` and the saved layout byte-identical |
| AC7 | `dia launch cluichetest --gateway-port=1` fails with a clear message (option not supported for this target) |
| AC8 | A start-up failure under `--automation` prints `DIA_FAILED` and exits non-zero |
| AC9 | DiaCLI pytest covers the argument building for the new options (no launch needed) |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| EAU-002 localhost-only, off without `--automation` | Every new switch needs `--automation`; CEF DevTools binds localhost |
| EAU-005 port scheme | Fixed defaults for humans; the harness passes free ports and reads them back from `DIA_READY` |
| CLAUDE.md: always go through `dia launch` | The harness never starts `CluicheEditor.exe` directly |

## Open Design Questions

1. **Stdout from a Windows GUI app.** The editor is a `wWinMain` app with no console. stdout reaches a parent that redirected it, which is how `dia launch` and the harness run it, but not a double-click launch. That is fine for automation. If it proves unreliable, add `--ready-file=<path>` and write the same JSON to that file.
