---
schema: dia.module.v1
module_id: dia.bgfx
name: DiaBgfx
owner_team: TBD
layer: domain/visual/core
status: active
maturity: dev

path: Dia/DiaBgfx
language: cpp
parent_module_id: dia.root

summary: >
  bgfx-based rendering backend implementing ICanvas for sprites, debug primitives,
  UI overlay compositing, CellField layers, and ImGui debug overlays. Provides Canvas,
  SpriteRenderer, DebugRenderer, UIOverlayRenderer, CellFieldRenderer, BgfxTextureHandle,
  ShaderProgram, BgfxImGuiBackend (DIA_DEBUG only), offscreen render targets,
  dynamic texture updates, and async colour readback.

intent: >
  Provide a renderer-agnostic GPU abstraction built on bgfx, with a multi-backend (D3D11/D3D12/Vulkan) implementation.

responsibilities:
  - Implement Dia::Graphics::ICanvas via Bgfx::Canvas
  - Provide BgfxTextureHandle implementing Dia::Graphics::ITexture
  - Implement Dia::UI::IUIRenderOverlay via UIOverlayRenderer
  - Render CellField layers via CellFieldRenderer (drains CellFieldRegistry on render thread, draws one layer per request in view 8 between entity and debug views)
  - Load and manage cooked bgfx shader programs (ShaderProgram)
  - Consume FrameData sub-components directly (no visitor pattern per RB-005)
  - Manage CellField geometry caching (topology-specific static geometry by grid size)
  - Provide offscreen render targets (colour + sampleable depth, RGBA8 or RGBA16F colour format; query byte size via ByteSize())
  - Support dynamic (updatable) textures via BgfxTextureHandle::CreateDynamic/Update
  - Provide async colour readback from render targets with frame-ticket synchronization
  - Write render target colour buffers to PNG via FrameCaptureWriter::WriteRgba8Png
  - Provide test helpers: headless render device (BgfxTestDevice), async readback testing utilities (BgfxTestReadback), and test shader library (BgfxTestShaders)

non_responsibilities:
  - Window creation or input handling (owned by DiaSDL::Window)
  - Asset discovery or loading orchestration (owned by DiaAssets or application layer)
  - Phase 2 3D rendering (DiaMesh3D, DiaRig3D, DiaSkinning3D)

public_api:
  headers:
    - Dia/DiaBgfx/Canvas.h
    - Dia/DiaBgfx/Renderers/SpriteRenderer.h
    - Dia/DiaBgfx/Renderers/DebugRenderer.h
    - Dia/DiaBgfx/Renderers/UIOverlayRenderer.h
    - Dia/DiaBgfx/Renderers/CellFieldRenderer.h
    - Dia/DiaBgfx/Renderers/CellFieldObservation.h
    - Dia/DiaBgfx/Renderers/CellFieldDrawParams.h
    - Dia/DiaBgfx/Renderers/Ortho2D.h
    - Dia/DiaBgfx/Renderers/CellFieldViewOrder.h
    - Dia/DiaBgfx/Resources/BgfxTextureHandle.h
    - Dia/DiaBgfx/Resources/ShaderProgram.h
    - Dia/DiaBgfx/Resources/RenderTarget.h
    - Dia/DiaBgfx/Resources/CellFieldGeometryCache.h
    - Dia/DiaBgfx/Capture/FrameCaptureWriter.h
    - Dia/DiaBgfx/Testing/BgfxTestDevice.h
    - Dia/DiaBgfx/Testing/BgfxTestReadback.h
    - Dia/DiaBgfx/Testing/BgfxTestShaders.h
  namespaces:
    - Dia::Bgfx
  entry_points:
    - Canvas
    - CanvasSettings
    - RendererType
    - SpriteRenderer
    - DebugRenderer
    - UIOverlayRenderer
    - CellFieldRenderer
    - CellFieldObservation
    - CellFieldDrawParams
    - Ortho2D
    - CellFieldViewOrder
    - BgfxTextureHandle
    - ShaderProgram
    - RenderTarget
    - RenderTargetDesc
    - TextureFormat
    - FrameCaptureWriter
    - BgfxTestDevice
    - BgfxTestReadback
    - BgfxTestShaders
    - BgfxImGuiBackend  # DIA_DEBUG only

dependencies:
  required:
    - dia.core.core
    - dia.core.crc
    - dia.graphics.frame
    - dia.graphics.interface
    - dia.graphics.cellfield
    - dia.maths.vector
    - dia.ui
    - dia.core.debugdraw
    - dia.graphics
    - dia.imgui
    - dia.observation
    - dia.window
  forbidden: []
---

## CellField Rendering

CellFieldRenderer consumes CellField layers via Canvas::SetCellFieldRegistry(). The registry is drained on the render thread, with one draw request per layer in view 8 (between entity and debug views). All CellField-specific geometry is cached by topology and grid size in CellFieldGeometryCache for reuse across frames.

Shaders: vs_cellfield.sc, fs_cellfield.sc.
