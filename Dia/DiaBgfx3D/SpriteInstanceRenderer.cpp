#include "DiaBgfx3D/SpriteInstanceRenderer.h"

#include "DiaBgfx3D/RenderPipeline.h"
#include "DiaBgfx3D/SpriteStyleLimits.h"
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaMaths/Matrix/Matrix44.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>

namespace Dia
{
    namespace Bgfx3D
    {
        // ---- Pure CPU part --------------------------------------------------------------

        SpriteCameraBasis CameraBasisFromView(const Dia::Maths::Matrix44& view)
        {
            SpriteCameraBasis b;
            for (int c = 0; c < 3; ++c)
            {
                b.right[c] = view.m[0][c];
                b.up[c]    = view.m[1][c];
            }
            return b;
        }

        SpriteUniformBlock BuildSpriteUniforms(const SpriteStyle& s, const SwayParams* sway, const SpriteAtlasDesc& atlas,
                                               const SpriteCameraBasis& basis, float timeSeconds,
                                               const float* worldToUV)
        {
            SpriteUniformBlock u = {};
            for (int c = 0; c < 3; ++c)
            {
                u.camRight[c] = basis.right[c];
                u.camUp[c]    = basis.up[c];
            }
            u.worldUp[1] = 1.0f;
            u.worldUp[3] = s.groundDepthBias;

            u.sway0[0] = timeSeconds;
            u.sway1[3] = s.uprightBlend;
            if (sway != nullptr)
            {
                u.sway0[1] = sway->swayFreq;
                u.sway0[2] = sway->swayBaseAmp;
                u.sway0[3] = sway->swayGustAmp;
                u.sway1[0] = sway->swayPhaseScale;
                u.sway1[1] = sway->swayFalloffPower;
            }
            // Mode: 0 no sway, 1 sway, 2 sway + gust texture bound.
            u.sway1[2] = sway == nullptr ? 0.0f : (worldToUV != nullptr ? 2.0f : 1.0f);
            if (sway != nullptr && worldToUV != nullptr)
            {
                for (int c = 0; c < 4; ++c) u.gust[c] = worldToUV[c];
            }

            u.atlas[0] = static_cast<float>(atlas.cols);
            u.atlas[1] = static_cast<float>(atlas.rows);
            u.atlas[2] = s.cutoff;
            u.atlas[3] = s.alpha;

            const float k = 1.0f / 255.0f;
            u.ink[0] = static_cast<float>(s.inkColour & 0xFFu) * k;
            u.ink[1] = static_cast<float>((s.inkColour >> 8) & 0xFFu) * k;
            u.ink[2] = static_cast<float>((s.inkColour >> 16) & 0xFFu) * k;
            u.ink[3] = static_cast<float>((s.inkColour >> 24) & 0xFFu) * k;
            return u;
        }

        SpriteLayerState LayerState(SpriteLayer layer)
        {
            SpriteLayerState s;
            s.depthTest = true;
            if (layer == SpriteLayer::Cutout)
            {
                s.depthWrite = true;
                s.blend = false;
            }
            else
            {
                // Translucent and Decal: depth test, no depth write, alpha blend.
                s.depthWrite = false;
                s.blend = true;
            }
            return s;
        }

        const char* SpriteLayerName(SpriteLayer layer)
        {
            switch (layer)
            {
            case SpriteLayer::Cutout:      return "cutout";
            case SpriteLayer::Translucent: return "translucent";
            case SpriteLayer::Decal:       return "decal";
            }
            return "unknown";
        }

        uint16_t SpriteViewForLayer(const RenderPipeline& pipeline, Dia::Core::StringCRC layerName)
        {
            return pipeline.HasLayer(layerName) ? pipeline.ViewIdForLayer(layerName) : kSpriteViewSkip;
        }

        SpriteDrawViews MakeSpriteDrawViews(const RenderPipeline& pipeline, uint16_t width, uint16_t height)
        {
            using Dia::Core::StringCRC;
            SpriteDrawViews v;
            v.cutoutView      = SpriteViewForLayer(pipeline, StringCRC("cutout"));
            v.translucentView = SpriteViewForLayer(pipeline, StringCRC("translucent"));
            v.decalView       = SpriteViewForLayer(pipeline, StringCRC("decal"));
            v.width = width;
            v.height = height;
            return v;
        }

        uint32_t MaxAtlasIndex(const SpriteInstance* instances, uint32_t count)
        {
            if (instances == nullptr) return 0;
            uint32_t m = 0;
            for (uint32_t i = 0; i < count; ++i)
            {
                if (instances[i].atlasIndex > m) m = instances[i].atlasIndex;
            }
            return m;
        }

        PaletteIndexScan ScanPaletteIndex(const SpriteInstance* instances, uint32_t count)
        {
            PaletteIndexScan s;
            if (instances == nullptr) return s;
            for (uint32_t i = 0; i < count; ++i)
            {
                if ((instances[i].flags & kSpriteFlagUsePaletteTable) == 0) continue;
                if ((instances[i].flags & kSpriteFlagDirectColour) != 0) continue; // directColour ignores the table
                ++s.users;
                if (instances[i].primary > s.maxIndex) s.maxIndex = instances[i].primary;
            }
            return s;
        }

        bool PaletteScanInvalid(const PaletteIndexScan& scan, uint32_t entryCount)
        {
            return scan.users != 0 && scan.maxIndex >= entryCount;
        }

        // ---- Renderer -------------------------------------------------------------------

        bool SpriteInstanceRenderer::SetPaletteTable(const uint32_t* rgba3PerEntry, uint32_t entryCount)
        {
            if (entryCount > kMaxPaletteEntries || (entryCount != 0 && rgba3PerEntry == nullptr))
            {
                DIA_LOG_WARNING("BGFX", "SpriteInstanceRenderer::SetPaletteTable: rejected (%s, count %u, max %u); keeping the previous table",
                    entryCount > kMaxPaletteEntries ? "over the cap" : "null data", entryCount, kMaxPaletteEntries);
                return false;
            }
            for (uint32_t i = 0; i < entryCount * 3u; ++i) mPaletteTable[i] = rgba3PerEntry[i];
            mPaletteCount = entryCount;
            mPaletteDirty = true;
            mWarnedBadPalette = false;
            return true;
        }

        bool SpriteInstanceRenderer::Init()
        {
            bool ok = true;
            for (InstanceBuffer& b : mBuffers)
            {
                ok = b.Init(static_cast<uint32_t>(sizeof(SpriteInstance))) && ok;
            }
            for (uint16_t& u : mUniform) u = bgfx::kInvalidHandle;
            return ok;
        }

        bool SpriteInstanceRenderer::InitGpu(const char* cookedShaderRoot, const char* backendSubdir)
        {
            if (mGpuReady) return true;
            if (cookedShaderRoot == nullptr || backendSubdir == nullptr)
            {
                DIA_LOG_ERROR("BGFX", "SpriteInstanceRenderer::InitGpu: null shader root or backend");
                return false;
            }

            mCutoutProgram = new Dia::Bgfx::ShaderProgram();
            mTranslucentProgram = new Dia::Bgfx::ShaderProgram();
            if (!mCutoutProgram->LoadFromPath(cookedShaderRoot, backendSubdir, "3d/vs_sprite_instanced.bin", "3d/fs_sprite_cutout.bin")
                || !mTranslucentProgram->LoadFromPath(cookedShaderRoot, backendSubdir, "3d/vs_sprite_instanced.bin", "3d/fs_sprite_translucent.bin"))
            {
                DIA_LOG_ERROR("BGFX", "SpriteInstanceRenderer::InitGpu: failed to load the sprite programs from %s/%s", cookedShaderRoot, backendSubdir);
                delete mCutoutProgram; mCutoutProgram = nullptr;
                delete mTranslucentProgram; mTranslucentProgram = nullptr;
                return false;
            }

            static const char* const kNames[8] = { "u_spriteCamRight", "u_spriteCamUp", "u_spriteWorldUp", "u_spriteSway0",
                                                   "u_spriteSway1", "u_spriteAtlas", "u_spriteInk", "u_spriteGust" };
            for (int i = 0; i < 8; ++i)
                mUniform[i] = bgfx::createUniform(kNames[i], bgfx::UniformType::Vec4).idx;
            mUniform[8] = bgfx::createUniform("u_spritePalette", bgfx::UniformType::Vec4).idx;
            mPaletteSampler = bgfx::createUniform("s_spritePalette", bgfx::UniformType::Sampler).idx;
            // 3 x kMaxPaletteEntries RGBA8, point sampled, clamped, linear (no sRGB); updated in place.
            mPaletteTexture = bgfx::createTexture2D(3, static_cast<uint16_t>(kMaxPaletteEntries), false, 1, bgfx::TextureFormat::RGBA8,
                BGFX_SAMPLER_POINT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP).idx;
            mPaletteDirty = mPaletteCount != 0;
            mSampler = bgfx::createUniform("s_spriteAtlas", bgfx::UniformType::Sampler).idx;
            mGustSampler = bgfx::createUniform("s_spriteGust", bgfx::UniformType::Sampler).idx;

            // Unit quad: x in [-0.5, 0.5], y in [0, 1] (foot at the bottom centre).
            bgfx::VertexLayout layout;
            layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
            static const float kVerts[4 * 3] = { -0.5f, 0.0f, 0.0f,  0.5f, 0.0f, 0.0f,  0.5f, 1.0f, 0.0f,  -0.5f, 1.0f, 0.0f };
            static const uint16_t kIdx[6] = { 0, 1, 2, 0, 2, 3 };
            mQuadVb = bgfx::createVertexBuffer(bgfx::copy(kVerts, sizeof(kVerts)), layout).idx;
            mQuadIb = bgfx::createIndexBuffer(bgfx::copy(kIdx, sizeof(kIdx))).idx;

            mGpuReady = bgfx::isValid(bgfx::VertexBufferHandle{ mQuadVb }) && bgfx::isValid(bgfx::IndexBufferHandle{ mQuadIb });
            if (!mGpuReady)
                DIA_LOG_ERROR("BGFX", "SpriteInstanceRenderer::InitGpu: could not create the unit quad");
            return mGpuReady;
        }

        void SpriteInstanceRenderer::Shutdown()
        {
            for (InstanceBuffer& b : mBuffers)
            {
                b.Shutdown();
            }
            if (mGpuReady)
            {
                for (uint16_t& u : mUniform)
                {
                    if (u != bgfx::kInvalidHandle) Dia::Bgfx::Destroy(bgfx::UniformHandle{ u });
                    u = bgfx::kInvalidHandle;
                }
                if (mSampler != bgfx::kInvalidHandle) Dia::Bgfx::Destroy(bgfx::UniformHandle{ mSampler });
                mSampler = bgfx::kInvalidHandle;
                if (mGustSampler != bgfx::kInvalidHandle) Dia::Bgfx::Destroy(bgfx::UniformHandle{ mGustSampler });
                mGustSampler = bgfx::kInvalidHandle;
                if (mPaletteSampler != bgfx::kInvalidHandle) Dia::Bgfx::Destroy(bgfx::UniformHandle{ mPaletteSampler });
                mPaletteSampler = bgfx::kInvalidHandle;
                if (mPaletteTexture != bgfx::kInvalidHandle) Dia::Bgfx::Destroy(bgfx::TextureHandle{ mPaletteTexture });
                mPaletteTexture = bgfx::kInvalidHandle;
                Dia::Bgfx::Destroy(bgfx::VertexBufferHandle{ mQuadVb });
                Dia::Bgfx::Destroy(bgfx::IndexBufferHandle{ mQuadIb });
                mQuadVb = mQuadIb = bgfx::kInvalidHandle;
                mGpuReady = false;
            }
            delete mCutoutProgram; mCutoutProgram = nullptr;
            delete mTranslucentProgram; mTranslucentProgram = nullptr;
        }

        void SpriteInstanceRenderer::SetGustTexture(unsigned short textureIdx, const float worldToUV[4])
        {
            if (textureIdx == 0xFFFF || worldToUV == nullptr)
            {
                mGustTexture = 0xFFFF;
                for (float& f : mGustWorldToUV) f = 0.0f;
                return;
            }
            mGustTexture = textureIdx;
            for (int c = 0; c < 4; ++c) mGustWorldToUV[c] = worldToUV[c];
        }

        bool SpriteInstanceRenderer::SetStaticInstances(SpriteLayer layer, const SpriteInstance* instances, uint32_t count)
        {
            // Validation, warning log and GPU upload are InstanceBuffer's; a rejected call keeps the previous set.
            const bool ok = Buffer(layer).SetStatic(instances, count);
            if (ok)
            {
                const uint32_t i = static_cast<uint32_t>(layer);
                mMaxIndex[i] = MaxAtlasIndex(instances, count);
                mPalScan[i] = ScanPaletteIndex(instances, count);
                mWarnedBadIndex[i] = false;
                if (count != 0) ++mInstanceUploads;
            }
            return ok;
        }

        uint32_t SpriteInstanceRenderer::StaticCount(SpriteLayer layer) const
        {
            return Buffer(layer).StaticCount();
        }

        bool SpriteInstanceRenderer::SubmitDynamic(SpriteLayer layer, const SpriteInstance* instances, uint32_t count)
        {
            const uint32_t li = static_cast<uint32_t>(layer);
            const InstanceSubmitResult r = ValidateInstanceSubmit(instances, count, kMaxInstances);
            if (r == InstanceSubmitResult::NullData || r == InstanceSubmitResult::TooMany)
            {
                DIA_LOG_WARNING("BGFX", "SpriteInstanceRenderer::SubmitDynamic: rejected %s set (%s, count %u); skipping the draw",
                    SpriteLayerName(layer),
                    r == InstanceSubmitResult::TooMany ? "over the cap" : "null data", count);
                mDynMaxIndex[li] = 0;
                return false;
            }
            if (!mGpuReady)
                return false; // transient buffers need bgfx; nothing to keep
            if (!Buffer(layer).AcquireDynamic(instances, count)) // warns on pool exhaustion
            {
                mDynMaxIndex[li] = 0;
                return false;
            }
            mDynMaxIndex[li] = MaxAtlasIndex(instances, count);
            mDynPalScan[li] = ScanPaletteIndex(instances, count);
            ++mInstanceUploads;
            return true;
        }

        uint32_t SpriteInstanceRenderer::DynamicCount(SpriteLayer layer) const
        {
            return Buffer(layer).DynamicCount();
        }

        void PublishSpriteMetrics(Dia::Observation::Metric::Gauge* spritesDrawn, Dia::Observation::Metric::Gauge* spriteDraws,
                                  const DrawCounters& counters)
        {
            if (spritesDrawn != nullptr) spritesDrawn->Set(static_cast<double>(counters.instancesDrawn));
            if (spriteDraws != nullptr)  spriteDraws->Set(static_cast<double>(counters.drawCalls));
        }

        void SpriteInstanceRenderer::EndFrame()
        {
            PublishSpriteMetrics(mMetricSpritesDrawn, mMetricSpriteDraws, mCounters);
            for (uint32_t i = 0; i < kSpriteLayerCount; ++i)
            {
                mBuffers[i].BeginFrame(); // drops this frame's transient set, re-arms its warning
                mDynMaxIndex[i] = 0;
                mDynPalScan[i] = PaletteIndexScan();
            }
        }

        void SpriteInstanceRenderer::Draw(const SpriteDrawViews& views, const Dia::Graphics3D::Camera3D& camera,
                                          const SpriteAtlas& atlas, const SpriteStyle& styleIn, float timeSeconds,
                                          const SwayParams* swayIn)
        {
            mCounters.Reset();

            // Sidecar ranges: clamp copies, warn once per excursion (the latch resets when back in range).
            SpriteStyle style = styleIn;
            const uint32_t styleClamped = ClampSpriteStyle(style);
            if (styleClamped != 0 && !mStyleOutOfRange)
            {
                ++mStyleClampWarnings;
                DIA_LOG_WARNING("BGFX", "SpriteInstanceRenderer::Draw: %u SpriteStyle field(s) outside the sidecar range; clamped", styleClamped);
            }
            mStyleOutOfRange = styleClamped != 0;

            SwayParams swayClamped;
            const SwayParams* sway = nullptr;
            if (swayIn != nullptr)
            {
                swayClamped = *swayIn;
                const uint32_t n = ClampSwayParams(swayClamped);
                if (n != 0 && !mSwayOutOfRange)
                {
                    ++mSwayClampWarnings;
                    DIA_LOG_WARNING("BGFX", "SpriteInstanceRenderer::Draw: %u SwayParams field(s) outside the sidecar range; clamped", n);
                }
                mSwayOutOfRange = n != 0;
                sway = &swayClamped;
            }
            else
            {
                mSwayOutOfRange = false;
            }

            if (!mGpuReady || !atlas.IsValid())
            {
                EndFrame();
                return;
            }

            const bool useGust = sway != nullptr && HasGustTexture();
            const SpriteUniformBlock u = BuildSpriteUniforms(style, sway, atlas.Desc(), CameraBasisFromView(camera.view), timeSeconds,
                                                           useGust ? mGustWorldToUV : nullptr);
            // Stage 1 always needs a valid texture; without a gust texture the atlas stands in (never read).
            const uint16_t gustTex = useGust ? mGustTexture : atlas.TextureIdx();
            // Table: re-upload only when it changed (no instance upload involved).
            if (mPaletteDirty && mPaletteTexture != bgfx::kInvalidHandle && mPaletteCount != 0)
            {
                bgfx::updateTexture2D(bgfx::TextureHandle{ mPaletteTexture }, 0, 0, 0, 0, 3, static_cast<uint16_t>(mPaletteCount),
                                      bgfx::copy(mPaletteTable, mPaletteCount * 3u * static_cast<uint32_t>(sizeof(uint32_t))));
                ++mPaletteUploads;
            }
            mPaletteDirty = false;
            const uint16_t paletteTex = mPaletteCount != 0 && mPaletteTexture != bgfx::kInvalidHandle ? mPaletteTexture : atlas.TextureIdx();
            const float paletteUniform[4] = { static_cast<float>(mPaletteCount), 0.0f, 0.0f, 0.0f };
            float viewMtx[16], projMtx[16];
            camera.view.GetColumnMajor(viewMtx);
            camera.projection.GetColumnMajor(projMtx);

            const uint32_t cellCount = static_cast<uint32_t>(atlas.Desc().cols) * atlas.Desc().rows;
            const SpriteLayer layers[kSpriteLayerCount] = { SpriteLayer::Cutout, SpriteLayer::Decal, SpriteLayer::Translucent };
            for (SpriteLayer layer : layers)
            {
                const uint32_t li = static_cast<uint32_t>(layer);
                InstanceBuffer& buf = Buffer(layer);
                if (buf.StaticCount() == 0 && buf.DynamicCount() == 0)
                    continue;

                // One zone per layer submit loop (AC 13): bgfx.sprites.cutout / .decal / .translucent.
                const char* zoneName = layer == SpriteLayer::Cutout ? "bgfx.sprites.cutout"
                                     : layer == SpriteLayer::Decal  ? "bgfx.sprites.decal" : "bgfx.sprites.translucent";
                DIA_PROFILE_SCOPE_NAMED(layerZone, zoneName, Dia::Observation::Profile::Category::kDiaGraphics);

                if (buf.StaticCount() != 0 && mMaxIndex[li] >= cellCount && !mWarnedBadIndex[li])
                {
                    mWarnedBadIndex[li] = true;
                    DIA_LOG_WARNING("BGFX", "SpriteInstanceRenderer: %s set holds atlas index %u but the atlas has %u cells; those instances draw nothing",
                        SpriteLayerName(layer), mMaxIndex[li], cellCount);
                }
                if (buf.DynamicCount() != 0 && mDynMaxIndex[li] >= cellCount && !mWarnedBadDynIndex[li])
                {
                    mWarnedBadDynIndex[li] = true;
                    DIA_LOG_WARNING("BGFX", "SpriteInstanceRenderer: %s dynamic set holds atlas index %u but the atlas has %u cells; those instances draw nothing",
                        SpriteLayerName(layer), mDynMaxIndex[li], cellCount);
                }

                if (!mWarnedBadPalette
                    && ((buf.StaticCount() != 0 && PaletteScanInvalid(mPalScan[li], mPaletteCount))
                        || (buf.DynamicCount() != 0 && PaletteScanInvalid(mDynPalScan[li], mPaletteCount))))
                {
                    mWarnedBadPalette = true;
                    DIA_LOG_WARNING("BGFX", "SpriteInstanceRenderer: %s set uses a palette index outside the table (%u entries); those instances draw in the ink colour",
                        SpriteLayerName(layer), mPaletteCount);
                }

                const uint16_t view = layer == SpriteLayer::Cutout ? views.cutoutView
                                    : layer == SpriteLayer::Decal  ? views.decalView : views.translucentView;
                if (view == kSpriteViewSkip)
                {
                    if (!mWarnedNoView[li])
                    {
                        mWarnedNoView[li] = true;
                        DIA_LOG_WARNING("BGFX", "SpriteInstanceRenderer: no pipeline view for the %s layer; its sprites are not drawn", SpriteLayerName(layer));
                    }
                    continue;
                }
                bgfx::setViewTransform(view, viewMtx, projMtx);
                if (views.width != 0 && views.height != 0)
                    bgfx::setViewRect(view, 0, 0, views.width, views.height);

                const SpriteLayerState ls = LayerState(layer);
                uint64_t state = BGFX_STATE_WRITE_RGB;
                if (ls.depthTest)  state |= BGFX_STATE_DEPTH_TEST_LESS;
                if (ls.depthWrite) state |= BGFX_STATE_WRITE_Z | BGFX_STATE_WRITE_A;
                if (ls.blend)      state |= BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA);

                Dia::Bgfx::ShaderProgram* program = layer == SpriteLayer::Cutout ? mCutoutProgram : mTranslucentProgram; // decal reuses the translucent program

                // At most two draws per layer: the static set, then this frame's dynamic set.
                // bgfx clears the draw state on submit, so it is set again for each.
                for (int pass = 0; pass < 2; ++pass)
                {
                    const bool dynamic = pass == 1;
                    if ((dynamic ? buf.DynamicCount() : buf.StaticCount()) == 0)
                        continue;

                    bgfx::setUniform(bgfx::UniformHandle{ mUniform[0] }, u.camRight);
                    bgfx::setUniform(bgfx::UniformHandle{ mUniform[1] }, u.camUp);
                    bgfx::setUniform(bgfx::UniformHandle{ mUniform[2] }, u.worldUp);
                    bgfx::setUniform(bgfx::UniformHandle{ mUniform[3] }, u.sway0);
                    bgfx::setUniform(bgfx::UniformHandle{ mUniform[4] }, u.sway1);
                    bgfx::setUniform(bgfx::UniformHandle{ mUniform[5] }, u.atlas);
                    bgfx::setUniform(bgfx::UniformHandle{ mUniform[6] }, u.ink);
                    bgfx::setUniform(bgfx::UniformHandle{ mUniform[7] }, u.gust);
                    bgfx::setUniform(bgfx::UniformHandle{ mUniform[8] }, paletteUniform);
                    bgfx::setTexture(2, bgfx::UniformHandle{ mPaletteSampler }, bgfx::TextureHandle{ paletteTex });
                    bgfx::setTexture(0, bgfx::UniformHandle{ mSampler }, bgfx::TextureHandle{ atlas.TextureIdx() });
                    bgfx::setTexture(1, bgfx::UniformHandle{ mGustSampler }, bgfx::TextureHandle{ gustTex });
                    bgfx::setVertexBuffer(0, bgfx::VertexBufferHandle{ mQuadVb });
                    bgfx::setIndexBuffer(bgfx::IndexBufferHandle{ mQuadIb });
                    bgfx::setState(state);
                    if (!buf.Bind(dynamic))
                        continue;

                    bgfx::submit(view, bgfx::ProgramHandle{ program->GetProgramHandle() });

                    mCounters.Add(dynamic ? BuildInstanceDrawPlan(0, buf.DynamicCount())
                                          : BuildInstanceDrawPlan(buf.StaticCount(), 0));
                }
            }
            EndFrame();
        }
    } // namespace Bgfx3D
} // namespace Dia
