---
schema: dia.module.v1
module_id: dia.cellfieldbake
name: DiaCellFieldBake
owner_team: TBD
layer: domain/visual/core
status: active
maturity: dev

path: Dia/DiaCellFieldBake
language: cpp
parent_module_id: dia.root

summary: >
  Data-only library that turns per-cell layers on a hex grid into continuous per-texel fields.
  Smooth scalar fields, majority class, owner cell, margin field, and queries. No GPU code.

intent: >
  Provide reusable baking logic for converting discrete cell-based data into continuous raster
  fields suitable for rendering or analysis. Pure data transformation library with no rendering
  or GPU vocabulary.

responsibilities:
  - Smooth scalar fields using two-ring Gaussian average at noise-warped points
  - Compute majority primary and secondary class fields
  - Track owner cell for each texel
  - Generate margin fields for cell boundaries
  - Provide OwnerAt and SampleAt query functions
  - Ensure deterministic, hashable output
  - Support tiled BakeRegion operations
  - Namespace Dia::CellFieldBake::

non_responsibilities:
  - GPU upload, textures, or shader code (owned by DiaBgfx/DiaBgfx3D)
  - Terrain vocabulary such as relief, lakes, sea, rivers (owned by Draoi's DraoiHexWorldTerrainBake)
  - Per-tick channels or simulation updates
  - Runtime simulation logic

public_api:
  headers:
    - Dia/DiaCellFieldBake/CellFieldBake.h
    - Dia/DiaCellFieldBake/TexelOwner.h
    - Dia/DiaCellFieldBake/CellFieldBakeRegistry.h
    - Dia/DiaCellFieldBake/CellFieldTiles.h
    - Dia/DiaCellFieldBake/BakeWorld.h
  namespaces:
    - Dia::CellFieldBake
  entry_points: []

dependencies:
  required:
    - dia.core
    - dia.graphics
    - dia.celllayers
    - dia.observation
    - dia.parallelexecutor
  forbidden:
    - dia.bgfx
    - dia.bgfx3d
---

# DiaCellFieldBake Module

Data-only library for converting per-cell hex grid layers into continuous per-texel fields.

## Overview

DiaCellFieldBake provides algorithms for transforming discrete cell-based data (from `DiaCellLayers`) into continuous raster fields. The output fields are suitable for GPU upload, rendering, or offline analysis.

## Key Features

- **Smooth scalar fields**: Two-ring Gaussian averaging with noise warping
- **Class majority**: Primary and secondary class determination per texel
- **Owner tracking**: Each texel records its owner cell
- **Margin fields**: Boundary detection between cells
- **Deterministic output**: Hashable results for caching and testing
- **Tiled baking**: Support for large regions via BakeRegion tiling

## Design Constraints

This module is data-only and does not depend on GPU or rendering libraries. It consumes `CellField` and `CellLayerRegistry` from `DiaCellLayers` and outputs plain memory buffers.

GPU upload and texture management are handled by consumers in `DiaBgfx` or game-specific rendering modules.

## Future Extensions

- Parallel execution support (via `DiaParallelExecutor` in later features)
- Additional filter kernels beyond Gaussian
- Support for vector fields
