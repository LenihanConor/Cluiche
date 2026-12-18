---
schema: dia.module.v1
module_id: dia.api
name: DiaAPI
layer: foundation/services
path: Dia/DiaAPI
status: active
maturity: dev
parent_module_id: dia.root

summary: >
  Lightweight command-dispatch API layer. Modules register named JSON commands;
  external tools (editor, automation, debug clients) invoke them over the debug channel.

responsibilities:
  - Named command registration and dispatch
  - JSON request/response serialisation
  - Command registry (StringCRC → handler)

non_responsibilities:
  - Transport (owned by DiaDebugServer / DiaWebSocket)
  - Game logic

dependencies:
  required:
    - dia.core
    - dia.json
    - dia.observation
    - dia.python
  forbidden: []
---

## Public API

- `CommandRegistry/CommandRegistry.h` - command registration and dispatch
- `CommandRegistry/ValueParam.h` - shared parameter description
- `CommandRegistry/CommandEffect.h` - `CommandEffect` (kUnspecified/kObserve/kControl/kDestructive), `CommandEffectToString`, `CommandRisk`, `CommandRiskCheck`; `CheckCommandRisk(name, params)` runs a command's optional `riskCheck` (JSON registry first, then CLI; throwing hook = risky)
- `CommandRegistry/CommandMeta.h` - `CommandMeta`, `ValueParamToJson`, `ParamJsonStyle` (kCompact default / kFull), `CommandMetaToJson` (one JSON listing shape; description, category, owner, noArgs, effect, params[]). `CommandInfo` / `CommandInfoJson` hold a `CommandMeta meta` plus `riskCheck`
