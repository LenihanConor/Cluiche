---
schema: dia.module.v1
module_id: draoi.hexworldterrain
name: DraoiHexWorldTerrain
path: Draoi/HexWorld/DraoiHexWorldTerrain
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
    - dia.pathfinding
    - dia.geometry2d
    - dia.attribute
    - dia.observation
  forbidden: []
public_api:
  headers:
    - DraoiHexWorldTerrain/TerrainGenerator.h
    - DraoiHexWorldTerrain/BiomeClassify.h
    - DraoiHexWorldTerrain/RegionsAndSites.h
    - DraoiHexWorldTerrain/TerrainFieldContribution.h
    - DraoiHexWorldTerrain/SiteRegistry.h
    - DraoiHexWorldTerrain/GuaranteeSpec.h
    - DraoiHexWorldTerrain/WorldGenSession.h
    - DraoiHexWorldTerrain/WorldJson.h
    - DraoiHexWorldTerrain/WorldOverlayGeometry.h
    - DraoiHexWorldTerrain/WorldLayerSource.h
    - DraoiHexWorldTerrain/TerrainFieldOffer.h
    - DraoiHexWorldTerrain/TerrainOverlays.h
  namespaces:
    - Draoi::HexWorld::
  entry_points: []
responsibilities:
  - World Generation style hex world generator (terrain, biome classification, regions, sites, validation, session, JSON and files)
non_responsibilities:
  - Game content such as guarantees.json, biomes.json and strata.json (stays in the application)
  - Modules, wiring and execution ordering (application)
  - View host
---
# DraoiHexWorldTerrain

Draoi package for the hex world terrain generator. Static library, depends on Dia and DraoiHexWorld. Source moved in from CoW/Shared/WorldGeneration under @docs/specs/features/draoi/extract-hexworld-terrain.md.

## View seams

`TerrainFieldOffer` implements `IHexWorldFieldOffer` over a `WorldGenSession` (WorldLayerSource layers plus extra-strata layers, same ids, groups and order as the CoW view host; always ready). `TerrainRiversOverlay`, `TerrainNeighboursOverlay`, `TerrainRegionEdgesOverlay` (palette injected by the caller) and `TerrainMarkerOverlay` (from the guarantee spec) implement `IHexWorldOverlay` over the view's `SharedWorldHexGrid`. Depends on DraoiHexWorld seams only, never on DraoiHexWorldView.

## WorldGenSession path and document seams

Added for asset-bundle consumer adoption (beside the name-based surface, which is unchanged). All are all-or-nothing and reply `{success:false, error}` without touching the session on failure:
- `BuildWorldDocumentText(text, error)`: the canonical `.wld.json` text of the current world (what the content hash is taken over).
- `ExportWorldToPath(absolutePath, root)`: same bytes as `ExportWorld`, to any absolute path (temp file + rename); `root` optionally confines the path.
- `ImportWorldFromPath(absolutePath)` / `ImportWorldFromText(text, name, label)`: import a file or in-memory text; locked world, same checks as `ImportWorld`.
- `ValidateFile(absolutePath, root)`: runs the guarantee set over a file without changing the loaded world, its revision or the kept evidence. `RunValidation` is the shared guarantee runner.
