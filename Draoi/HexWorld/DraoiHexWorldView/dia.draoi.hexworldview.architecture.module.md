---
schema: dia.module.v1
module_id: draoi.hexworldview
name: DraoiHexWorldView
path: Draoi/HexWorld/DraoiHexWorldView
parent_module_id: draoi.root
layer: draoi
status: active
maturity: alpha
version: "1.0"
dependencies:
  required:
    - draoi.hexworld
    - dia.core
    - dia.maths
    - dia.observation
    - dia.valueschema
  forbidden: []
public_api:
  headers:
    - DraoiHexWorldView/HexWorldViewConfig.h
  namespaces:
    - Draoi::HexWorld::
  entry_points: []
responsibilities:
  - Shared in-game hex world data view (DraoiHexWorldView): view config loader and validation (config picks, sims offer), later the view, camera controller and overlay hosting
non_responsibilities:
  - Modules, bus, debug domains, module wiring or execution ordering (application)
  - Game content such as the view config files and sidecars (stay in the application)
---
# DraoiHexWorldView

Draoi package for the shared hex world data view. Static library, plain classes only, depends on Dia and DraoiHexWorld core. Built under @docs/specs/features/draoi/extract-hexworld-view.md; plan @docs/specs/features/draoi/extract-hexworld-view.plan.md.

`HexWorldViewConfig` loads a JSON view config (`ViewConfig.schema.json`) naming which offered fields (`IHexWorldFieldOffer`) appear, in picker order, and resolves labels, ranges, ramps and hotkeys (sidecar first, config only when the sidecar lacks a value).
