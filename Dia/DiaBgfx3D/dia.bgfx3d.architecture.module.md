---
schema: dia.module.v1
module_id: dia.bgfx3d
name: DiaBgfx3D
owner_team: TBD
layer: domain/visual/core
status: active
maturity: dev

path: Dia/DiaBgfx3D
language: cpp
parent_module_id: dia.bgfx

summary: >
  Phase 2 3D rendering layer extending DiaBgfx::Canvas with Canvas3D, MaterialRegistry,
  and (when upstream modules ship) MeshRenderer, SkinnedMeshRenderer, ShadowRenderer,
  and MeshGpuCache. Canvas3D dispatches 3D passes before the inherited 2D passes;
  2D rendering (sprites, debug, UI, ImGui) works without modification from day one.

intent: >
  Add 3D mesh rendering on top of the Phase 1 bgfx canvas without modifying DiaBgfx.
  2D-only games link DiaBgfx only; games needing 3D link DiaBgfx3D which transitively
  pulls in the 3D producer chain (DiaMesh3D, DiaRig3D, DiaAnimation3D, DiaSkinning3D,
  DiaScene3D) as those modules are implemented.

responsibilities:
  - Provide Dia::Bgfx3D::Canvas3D extending Dia::Bgfx::Canvas
  - Dispatch 3D sub-renderer passes before inherited 2D passes in ProcessFrame(FrameData3D)
  - Provide Dia::Bgfx3D::MaterialRegistry — StringCRC to ShaderProgram + base colour mapping
  - Provide MeshRenderer (lit static meshes, up to 32 directional and 32 point lights), ShadowRenderer (shadow-map pass) and DebugGeometry3DRenderer
  - Provide MeshGpuCache — lazy vertex/index upload for registered meshes
  - Redirect scene views to offscreen render targets via SetSceneTarget (available as a building block for downstream post-processing)
  - Present the scene target onto the backbuffer (SceneTargetPresent, view 9, between the scene views and the 2D views); Canvas3D::SetPresentSceneTarget(false) opts out for games with their own post chain
  - Map named render layers (RenderPipeline, default shadow/opaque/decal/cutout/particles/translucent/post/debug3d/ui) to bgfx view ids and draw order; Canvas3D::GetRenderPipeline(); RenderPipeline::LoadFromFile/LoadFromString read a standalone <game>.renderpipeline.json (layers, sceneTarget, passes; all-or-nothing, bad file keeps the previous pipeline)
  - Run the enabled post passes (PostPassRunner, ping-pong targets, views 14-21) over the scene target before the present; RenderPipeline::BuildPostPlan is the pure step plan, SetPassEnabled/IsPassEnabled toggle passes at runtime; cooked programs: post/composite (scene colour x exposure; 1.0 = identity)
  - Pass parameters: the file declares `paramSets` and a pass's `params` must name one (undeclared fails the load). Plain structs (PostCompositeParams) carry the values; DiaBgfx3D has no DiaAttribute dependency, so the application binds its ParameterFile/AttributeSet through ParamBinding and pushes the struct with RenderPipeline::SetPassParams every frame (uploaded as uniform u_postParams, effective next frame, no reload)
  - Live reload: RenderPipelineReloader (DiaCore FileWatcher) re-runs the all-or-nothing LoadFromFile when the pipeline file changes; Canvas3D::WatchRenderPipelineFile starts it and SubmitScenePresent polls it; a bad edit keeps the previous pipeline and a reload recreates no GPU targets
  - Shared instance-data helper (InstanceBuffer) for hardware instancing, used by Instanced Sprites, Particles and Instanced Meshes: a pure CPU part (ValidateInstanceSubmit, IsValidInstanceStride, BuildInstanceDrawPlan: at most 2 draws per group, DrawCounters) plus a thin bgfx part (one static vertex buffer kept on a rejected replace, per-frame transient buffer via allocInstanceDataBuffer that logs once per frame and skips instead of asserting); cap kMaxInstances = 65536; stride fixed per buffer and a multiple of 16 (bgfx rule)
  - Instanced Sprites (SpriteInstanceRenderer, in progress): 48-byte SpriteInstance record (flag bits rigid/flipX/usePaletteTable/groundAligned/directColour), two layers (Cutout, Translucent) each with its own static InstanceBuffer; SetStaticInstances replaces a layer's set, rejects null+count or count > kMaxInstances with a warning and keeps the previous set; count 0 clears. SpriteAtlas (grid atlas loaded from a PNG via stb_image, uploaded with a CPU-generated full mip chain, no sRGB and no premultiply so mask channels average linearly; pure helpers for desc validation, cell index to (col,row), UV rects, MipCount and GenerateMipChainRgba8) is built. Shaders (vs_sprite_instanced, fs_sprite_cutout, fs_sprite_translucent; cooked for dx11/dx12/vulkan) and their unit-tested CPU reference (SpriteMath: BillboardAxes/BillboardCorner, SwayOffset, DecodePalette, lane pack/unpack) are built. The instance record is read as three vec4 lanes: i_data0 = (x,y,z,scale), i_data1 = (atlasIndex|flags<<16, phaseSeed, primary, secondary), i_data2 = (accent, reserved x3); integer words are unpacked with floatBitsToUint (asuint on HLSL), RGBA8 as r=bits 0-7 .. a=bits 24-31. Uniforms (vec4, all look numbers come in as uniforms): u_spriteCamRight, u_spriteCamUp, u_spriteWorldUp, u_spriteSway0 (time, freq, baseAmp, gustAmp), u_spriteSway1 (phaseScale, falloffPower, gust, uprightBlend), u_spriteAtlas (cols, rows, cutoff, alpha), u_spriteInk; sampler s_spriteAtlas stage 0. Varying.def.sc gotcha: do not put a comment line directly above a varying declaration, shaderc drops the declaration after it. Drawing is built (task 4): SpriteInstanceRenderer::InitGpu (render thread; uniforms, unit quad, cooked programs vs_sprite_instanced + fs_sprite_cutout/translucent; Canvas3D::InitSpriteRenderer supplies the shader root/backend) and Draw(SpriteDrawViews, Camera3D, SpriteAtlas, SpriteStyle, time): at most one instanced draw per layer for the static set (LastDrawCalls/LastInstancesDrawn). Cutout = depth test LESS + depth write, no blend; Translucent = depth test, no depth write, alpha blend; the caller passes the view ids of the pipeline's cutout/translucent layers (no Canvas3D dependency) and Canvas3D routes the decal/cutout/particles/translucent layer views into the scene target (SceneTargetRouting::ApplyViews). Camera right/up are rows 0/1 of the view matrix (CameraBasisFromView). Unknown atlas index (>= cols*rows): Draw logs once per layer on channel BGFX and the vertex shader parks the instance outside the clip volume, so it draws nothing. SpriteAtlas::CreateFromRgba8 builds an atlas from memory (procedural atlases) through the same upload path as LoadFromPng. The dynamic path is pending
  - Forward frame submission events to scene targets for readback coordination
  - Publish observability metrics: render-target byte size (bgfx.rt_bytes), dynamic texture updates per frame (bgfx.dyn_tex_updates_per_frame), and post passes per frame (bgfx.pipeline_passes)
  - Log channel: `BGFX`; profile scope per pass execution (bgfx.post_pass); observability codified in AC 8 (Feature F, Render Pipeline)
  - (Pending) SkinnedMeshRenderer — added when DiaSkinning3D ships (the skinned vertex shader exists)

non_responsibilities:
  - 2D rendering — owned by DiaBgfx (inherited unchanged)
  - Window creation or input handling — owned by DiaSDL
  - Asset discovery or loading — owned by DiaAsset/DiaAssetRuntime
  - PBR shading, IBL — out of scope (RB-001)
  - Post-processing stack (RB-001; render targets are available as a building block)

public_api:
  headers:
    - Dia/DiaBgfx3D/Canvas3D.h
    - Dia/DiaBgfx3D/Resources/MaterialRegistry.h
    - Dia/DiaBgfx3D/Resources/MeshGpuCache.h
    - Dia/DiaBgfx3D/SceneTargetRouting.h
    - Dia/DiaBgfx3D/SceneTargetPresent.h
    - Dia/DiaBgfx3D/RenderPipeline.h
    - Dia/DiaBgfx3D/PostPassRunner.h
    - Dia/DiaBgfx3D/RenderPipelineReloader.h
    - Dia/DiaBgfx3D/InstanceBuffer.h
    - Dia/DiaBgfx3D/SpriteInstance.h
    - Dia/DiaBgfx3D/SpriteInstanceRenderer.h
    - Dia/DiaBgfx3D/SpriteAtlas.h
    - Dia/DiaBgfx3D/SpriteMath.h
  namespaces:
    - Dia::Bgfx3D
  entry_points:
    - Canvas3D
    - MaterialRegistry
    - MaterialDescriptor
    - MeshGpuCache
    - GpuMesh
    - SceneTargetRouting
    - SceneTargetPresent
    - RenderPipeline
    - PostPassRunner
    - RenderPipelineReloader
    - InstanceBuffer
    - InstanceDrawPlan
    - DrawCounters
    - SpriteInstance
    - SpriteLayer
    - SpriteInstanceRenderer
    - SpriteAtlas
    - SpriteAtlasDesc
    - PostCompositeParams
    - PostPlan
    - BuildScenePresentViewRemap

dependencies:
  required:
    - dia.bgfx
    - dia.graphics.frame
    - dia.core.crc
    - dia.maths.vector
    - dia.mesh3d
    - dia.observation
    - dia.core.containers.arrays
    - dia.core.json
    - dia.core.filepath
    - dia.graphics.misc
    - dia.graphics3d
    - dia.maths.matrix
  forbidden: []
---
