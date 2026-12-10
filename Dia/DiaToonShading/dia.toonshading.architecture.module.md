---
schema: dia.module.v1
module_id: dia.toonshading
name: DiaToonShading
owner_team: TBD
layer: domain/visual/core
status: active
maturity: dev

path: Dia/DiaToonShading
language: cpp
parent_module_id: dia.root

summary: >
  Library of stylised toon shading techniques as bgfx shader includes plus parameter structs.
  Includes live under Shaders/toon/ and are used as #include <toon/...> from any consumer shader
  (Draoi, games). Offline cook only.

intent: >
  Give games reusable, tweakable toon shading building blocks (ink, noise, banding and so on) without
  each game copying shader code. Pure library: no world or gameplay vocabulary.

responsibilities:
  - Provide shader includes under Shaders/toon/ (cooked via the pipeline's bgfx shader cook, which adds every source root as a shaderc include path)
  - Provide plain parameter structs and sidecars for the look numbers of each technique (later tasks)
  - Provide test shaders under Testing/Shaders/ (one fragment shader per technique plus varying.def.sc) so the cook compiles every include
  - Namespace Dia::ToonShading::

non_responsibilities:
  - Render passes, views or frame submission - owned by DiaBgfx / DiaBgfx3D
  - World, terrain or gameplay vocabulary (TOON-001)
  - Depending on DiaBgfx3D from the shipped module (the future Testing project may, for the golden harness only)

public_api:
  headers:
    - Dia/DiaToonShading/ToonShading.h
    - Dia/DiaToonShading/ToonParams.h
    - Dia/DiaToonShading/InkParams.h
    - Dia/DiaToonShading/LightParams.h
    - Dia/DiaToonShading/PaletteParams.h
    - Dia/DiaToonShading/ShadowParams.h
    - Dia/DiaToonShading/MarkParams.h
    - Dia/DiaToonShading/OverlayParams.h
    - Dia/DiaToonShading/BandGradeParams.h
    - Dia/DiaToonShading/GradePresetsParams.h
    - Dia/DiaToonShading/GrainParams.h
    - Dia/DiaToonShading/HatchParams.h
    - Shaders/toon/common.sh
    - Shaders/toon/params.sh
    - Shaders/toon/ink.sh
    - Shaders/toon/light.sh
    - Shaders/toon/palette.sh
    - Shaders/toon/marks.sh
    - Shaders/toon/overlay.sh
    - Shaders/toon/grade.sh
    - Shaders/toon/grain.sh
    - Shaders/toon/hatch.sh
    - Dia/DiaToonShading/LineParams.h
    - Shaders/toon/lines.sh
    - Dia/DiaToonShading/BoilParams.h
    - Shaders/toon/boil.sh
  namespaces:
    - Dia::ToonShading
  entry_points: []

dependencies:
  required:
    - dia.core
    - dia.bgfx
    - dia.attribute
    - dia.valueschema
    - dia.observation
  forbidden:
    - dia.bgfx3d
---
