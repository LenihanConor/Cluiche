////////////////////////////////////////////////////////////////////////////////
// Filename: SpriteInstanceRenderer.h
//
// Instanced sprite renderer (Feature B). Static sets on three layers (Cutout, Translucent, Decal), built
// on InstanceBuffer, drawn with Draw(): at most two instanced draws per layer (static + dynamic).
// Gust, palette table and the other flag paths are later tasks.
//
// The pure CPU parts (camera basis, uniform block, layer render state, atlas-index scan) are free
// functions with no bgfx dependency and are unit tested. No bgfx types here (RB-006); no STL (PD-004).
//
// Depth: Cutout draws with depth test + write after the mesh pass; Translucent tests and does not
// write, after cutout. The caller passes the bgfx view ids (from the pipeline's `cutout` and
// `translucent` layers via Canvas3D::GetRenderPipeline().ViewIdForLayer), so this class does not
// depend on Canvas3D. Canvas3D routes those layer views into the scene target.
//
// Unknown atlas index (>= cols*rows): Draw logs a warning once per layer and the vertex shader
// emits the instance outside the clip volume, so it draws nothing.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaCore/CRC/StringCRC.h>
#include "DiaBgfx3D/InstanceBuffer.h"
#include "DiaBgfx3D/SpriteAtlas.h"
#include "DiaBgfx3D/SpriteInstance.h"

namespace Dia { namespace Observation { namespace Metric { class Gauge; } } }
namespace Dia { namespace Maths { class Matrix44; } }
namespace Dia { namespace Graphics3D { struct Camera3D; } }
namespace Dia { namespace Bgfx { class ShaderProgram; } }
namespace Dia { namespace Bgfx3D { class RenderPipeline; } }

namespace Dia
{
    namespace Bgfx3D
    {
        // Every look number comes in here (no shader literals). inkColour is an RGBA8 word
        // (r = bits 0-7 .. a = bits 24-31).
        struct SpriteStyle
        {
            uint32_t inkColour = 0xFF20242A;
            float alpha = 1.0f;                       // multiplies texel alpha on the translucent layer
            float uprightBlend = 0.35f;
            float cutoff = 0.5f;                      // cutout layer: discard when texel alpha < cutoff
            // groundAligned instances are pulled this many world units toward the camera (along the view
            // axis) so terrain on a gentle slope does not hide them. Sent in u_spriteWorldUp.w.
            float groundDepthBias = 0.05f;
        };

        // View id meaning "no such layer": Draw skips that layer (warns once) instead of drawing into a view.
        constexpr uint16_t kSpriteViewSkip = 0xFFFF;

        // Where and how big to draw. Views come from the pipeline layers; width/height are the
        // viewport in pixels (0 keeps the view's current rect).
        struct SpriteDrawViews
        {
            uint16_t cutoutView = 0;
            uint16_t translucentView = 0;
            uint16_t decalView = kSpriteViewSkip;     // skip: the decal layer is not drawn
            uint16_t width = 0;
            uint16_t height = 0;
        };

        // Views from the pipeline's cutout / translucent / decal layers. A layer the pipeline does not
        // have gets kSpriteViewSkip (so Draw skips it and warns once) rather than ViewIdForLayer's
        // fall-back to opaque.
        // One layer: its view id, or kSpriteViewSkip when the pipeline has no such layer.
        uint16_t SpriteViewForLayer(const RenderPipeline& pipeline, Dia::Core::StringCRC layerName);
        SpriteDrawViews MakeSpriteDrawViews(const RenderPipeline& pipeline, uint16_t width, uint16_t height);

        // Layer name for logs ("cutout", "translucent", "decal").
        const char* SpriteLayerName(SpriteLayer layer);

        // ---- Pure CPU part --------------------------------------------------------------

        // Camera right and up in world space (rows 0 and 1 of the view matrix: DiaMaths views are
        // column-vector, rows = right, up, -forward).
        struct SpriteCameraBasis
        {
            float right[3] = { 1.0f, 0.0f, 0.0f };
            float up[3]    = { 0.0f, 1.0f, 0.0f };
        };
        SpriteCameraBasis CameraBasisFromView(const Dia::Maths::Matrix44& view);

        // The vec4 uniforms of the sprite shaders (layout documented in vs_sprite_instanced.sc).
        struct SpriteUniformBlock
        {
            float camRight[4], camUp[4], worldUp[4], sway0[4], sway1[4], atlas[4], ink[4], gust[4];
        };
        // sway = null: no sway (sway1.z = 0, amplitudes 0; the shader skips the sway maths and the gust
        // sample). worldToUV = (scaleX, scaleY, offsetX, offsetY) of the optional gust texture; used only
        // with a sway; null means no gust texture (sway1.z = 1). With both, sway1.z = 2 and gust =
        // (x, z of the foot) * scale + offset sampled in the vertex shader.
        SpriteUniformBlock BuildSpriteUniforms(const SpriteStyle& style, const SwayParams* sway, const SpriteAtlasDesc& atlas,
                                               const SpriteCameraBasis& basis, float timeSeconds,
                                               const float* worldToUV = nullptr);

        // Depth/blend behaviour of a layer (the renderer maps it to bgfx state bits).
        struct SpriteLayerState
        {
            bool depthTest  = false;
            bool depthWrite = false;
            bool blend      = false;
        };
        SpriteLayerState LayerState(SpriteLayer layer);

        // Largest atlasIndex in a set (0 for null or count 0).
        uint32_t MaxAtlasIndex(const SpriteInstance* instances, uint32_t count);

        // Palette table limit (entries of 3 RGBA8 words); the table texture is 3 x kMaxPaletteEntries.
        constexpr uint32_t kMaxPaletteEntries = 256;

        // Scan of the instances that use the palette table: how many, and the largest index.
        struct PaletteIndexScan
        {
            uint32_t users = 0;
            uint32_t maxIndex = 0;
        };
        PaletteIndexScan ScanPaletteIndex(const SpriteInstance* instances, uint32_t count);
        // True when any palette-table instance has an index >= entryCount (or entryCount is 0).
        bool PaletteScanInvalid(const PaletteIndexScan& scan, uint32_t entryCount);

        // Writes a Draw's counters to the two sprite gauges (either may be null). Pure CPU, unit tested.
        void PublishSpriteMetrics(Dia::Observation::Metric::Gauge* spritesDrawn, Dia::Observation::Metric::Gauge* spriteDraws,
                                  const DrawCounters& counters);

        // ---- Renderer -------------------------------------------------------------------

        class SpriteInstanceRenderer
        {
        public:
            SpriteInstanceRenderer() = default;
            ~SpriteInstanceRenderer() { Shutdown(); }
            SpriteInstanceRenderer(const SpriteInstanceRenderer&) = delete;
            SpriteInstanceRenderer& operator=(const SpriteInstanceRenderer&) = delete;

            // Fixes the stride (sizeof(SpriteInstance)) on both layers. Does not touch bgfx.
            bool Init();

            // Render thread, after bgfx::init: creates the uniforms, the unit quad and loads the cooked
            // programs <root>/<backend>/3d/vs_sprite_instanced.bin + fs_sprite_cutout / fs_sprite_translucent.
            // Logs on channel BGFX and returns false on failure (Draw then draws nothing).
            bool InitGpu(const char* cookedShaderRoot, const char* backendSubdir);
            bool IsGpuReady() const { return mGpuReady; }

            void Shutdown();

            // Optional gust texture (bgfx texture idx; r channel = gust 0..1) sampled in the vertex shader
            // at the instance foot: uv = foot.xz * worldToUV.xy + worldToUV.zw. 0xFFFF (or a null
            // worldToUV) clears it: gust is then 0 and sway uses swayBaseAmp only. Stores state only; the
            // texture is owned by the caller and must outlive its use here.
            void SetGustTexture(unsigned short textureIdx, const float worldToUV[4]);
            bool HasGustTexture() const { return mGustTexture != 0xFFFF; }
            unsigned short GustTextureIdx() const { return mGustTexture; }
            const float* GustWorldToUV() const { return mGustWorldToUV; }

            // Palette table: entryCount entries of 3 RGBA8 words each (primary, secondary, accent), at most
            // kMaxPaletteEntries. Instances with kSpriteFlagUsePaletteTable use `primary` as the entry index;
            // changing the table recolours them on the next Draw with no instance upload (the table is a
            // small point-sampled RGBA8 texture, 3 x N, read in the vertex shader). entryCount == 0 clears
            // it. Null with entryCount > 0, or entryCount > kMaxPaletteEntries, returns false with a warning
            // and keeps the previous table. Works before InitGpu (uploaded on the next Draw).
            // An index >= entryCount (or no table) draws the ink colour; Draw warns once per table.
            bool SetPaletteTable(const uint32_t* rgba3PerEntry, uint32_t entryCount);
            uint32_t PaletteEntryCount() const { return mPaletteCount; }
            // Number of table GPU uploads so far, and of instance-buffer uploads (static sets and dynamic
            // submits that were accepted). A table change must move the first and not the second.
            uint32_t PaletteUploadCount() const { return mPaletteUploads; }
            uint32_t InstanceUploadCount() const { return mInstanceUploads; }

            // Replaces the layer's static set. count == 0 clears it (returns true). A null
            // pointer with count > 0, or count > kMaxInstances, returns false with a warning
            // and keeps the previous set.
            bool SetStaticInstances(SpriteLayer layer, const SpriteInstance* instances, uint32_t count);

            uint32_t StaticCount(SpriteLayer layer) const;

            // Dynamic (per-frame transient) set for this frame only. Call before Draw in the same
            // frame; Draw consumes it and ends the frame, dropping it, so the caller re-submits every
            // frame (a frame with no SubmitDynamic draws no dynamic set). Replaces an earlier submit
            // this frame; count == 0 clears it. A null pointer with count > 0, count > kMaxInstances
            // or an exhausted transient pool returns false with a warning (channel BGFX) and skips
            // the dynamic draw for the layer; never asserts. Returns false before InitGpu.
            bool SubmitDynamic(SpriteLayer layer, const SpriteInstance* instances, uint32_t count);
            uint32_t DynamicCount(SpriteLayer layer) const;

            // Submits at most two instanced draws per layer (the static set, then this frame's dynamic
            // set), however large either is. Sets the view transform and rect of both views from the
            // camera. No-op (counters 0) before InitGpu, without a valid atlas, or for an empty layer.
            // Always ends the frame: the dynamic sets are dropped afterwards.
            // sway: null (default) means no sway for this Draw, with no sway or gust cost in the shader.
            void Draw(const SpriteDrawViews& views, const Dia::Graphics3D::Camera3D& camera,
                      const SpriteAtlas& atlas, const SpriteStyle& style, float timeSeconds,
                      const SwayParams* sway = nullptr);

            // Counters of the last Draw (also published as the gauges below).
            uint32_t LastDrawCalls() const { return mCounters.drawCalls; }
            uint32_t LastInstancesDrawn() const { return mCounters.instancesDrawn; }

            // Observability (AC 13): gauges bgfx.sprites_drawn (instances drawn by the last Draw) and
            // bgfx.sprite_draws (draw calls of the last Draw). The application registers them and passes
            // them in (same pattern as Canvas3D::SetMetrics); null disables a gauge. Draw publishes after
            // every call, including the no-GPU / invalid-atlas early-outs (then both are 0).
            void SetMetrics(Dia::Observation::Metric::Gauge* spritesDrawn, Dia::Observation::Metric::Gauge* spriteDraws)
            {
                mMetricSpritesDrawn = spritesDrawn;
                mMetricSpriteDraws = spriteDraws;
            }

            // Draw clamps style and sway into their sidecar ranges (SpriteStyleLimits.h; NaN becomes the
            // default) and logs one warning per field set until the values are back in range. These count
            // those warnings, so a stuck out-of-range value shows as 1, not one per frame.
            uint32_t StyleClampWarnings() const { return mStyleClampWarnings; }
            uint32_t SwayClampWarnings() const { return mSwayClampWarnings; }

        private:
            InstanceBuffer&       Buffer(SpriteLayer layer)       { return mBuffers[static_cast<uint32_t>(layer)]; }
            const InstanceBuffer& Buffer(SpriteLayer layer) const { return mBuffers[static_cast<uint32_t>(layer)]; }

            void EndFrame();

            Dia::Observation::Metric::Gauge* mMetricSpritesDrawn = nullptr;
            Dia::Observation::Metric::Gauge* mMetricSpriteDraws = nullptr;

            InstanceBuffer mBuffers[kSpriteLayerCount];
            uint32_t       mMaxIndex[kSpriteLayerCount] = {};   // largest atlasIndex of each static set
            uint32_t       mDynMaxIndex[kSpriteLayerCount] = {}; // largest atlasIndex of this frame's dynamic set
            bool           mWarnedBadIndex[kSpriteLayerCount] = {};
            bool           mWarnedNoView[kSpriteLayerCount] = {};
            bool           mWarnedBadDynIndex[kSpriteLayerCount] = {};
            bool           mStyleOutOfRange = false, mSwayOutOfRange = false;   // latches: warn once per excursion
            uint32_t       mStyleClampWarnings = 0, mSwayClampWarnings = 0;
            DrawCounters   mCounters;

            uint32_t mPaletteTable[kMaxPaletteEntries * 3] = {};
            uint32_t mPaletteCount = 0;
            bool     mPaletteDirty = false;
            bool     mWarnedBadPalette = false;
            uint32_t mPaletteUploads = 0;
            uint32_t mInstanceUploads = 0;
            PaletteIndexScan mPalScan[kSpriteLayerCount];     // static sets
            PaletteIndexScan mDynPalScan[kSpriteLayerCount];  // this frame's dynamic sets
            uint16_t mPaletteTexture = 0xFFFF;
            uint16_t mPaletteSampler = 0xFFFF;

            bool     mGpuReady = false;
            uint16_t mQuadVb = 0xFFFF, mQuadIb = 0xFFFF;                  // bgfx handle idx
            uint16_t mUniform[9];                                          // camRight, camUp, worldUp, sway0, sway1, atlas, ink, gust, palette
            uint16_t mSampler = 0xFFFF;
            uint16_t mGustSampler = 0xFFFF;
            uint16_t mGustTexture = 0xFFFF;
            float    mGustWorldToUV[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            Dia::Bgfx::ShaderProgram* mCutoutProgram = nullptr;            // owned
            Dia::Bgfx::ShaderProgram* mTranslucentProgram = nullptr;       // owned
        };
    } // namespace Bgfx3D
} // namespace Dia
