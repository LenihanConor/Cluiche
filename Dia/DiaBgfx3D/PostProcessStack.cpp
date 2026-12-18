////////////////////////////////////////////////////////////////////////////////
// Filename: PostProcessStack.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/PostProcessStack.h"

#include <chrono>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>

namespace Dia
{
    namespace Bgfx3D
    {
        namespace
        {
            struct CompositeVertex { float x, y, z, u, v; uint32_t abgr; };
            const char* const kSamplerNames[3] = { "s_sceneColour", "s_sceneDepth", "s_prev" };
        }

        const char* const kCompositeUniformNames[kCompositeUniformCount] =
        {
            "u_postTilt", "u_postHaze", "u_postHazeColour", "u_postSky", "u_postSky2", "u_postSkyHorizon",
            "u_postSkyZenith", "u_postSkyCloud", "u_postSil", "u_postSil2", "u_postSilInk", "u_postMisc",
        };

        namespace
        {
            void UnpackColour(uint32_t rgba, float out[4])
            {
                for (int i = 0; i < 4; ++i)
                    out[i] = static_cast<float>((rgba >> (8 * i)) & 0xFFu) / 255.0f;
            }
            void Set4(float out[4], float a, float b, float c, float d) { out[0] = a; out[1] = b; out[2] = c; out[3] = d; }
        }

        void PackCompositeUniforms(const CompositeParams& p, float timeSeconds, uint16_t width, uint16_t height,
                                   float out[kCompositeUniformCount][4])
        {
            Set4(out[0], p.tilt.strength, p.tilt.focusY, p.tilt.bandHalfWidth, p.tilt.maxBlurPx);
            Set4(out[1], p.haze.strength, p.haze.startDistance, p.haze.scaleDistance, p.haze.maxBlend);
            UnpackColour(p.haze.colour, out[2]);
            Set4(out[3], p.sky.enabled ? 1.0f : 0.0f, p.sky.cloudAmount, p.sky.cloudScale, p.sky.cloudDriftSpeed);
            Set4(out[4], p.sky.cloudEdgeInk, p.sky.depthThreshold, p.sky.cloudEdgeWidth, 0.0f);
            UnpackColour(p.sky.horizon, out[5]);
            UnpackColour(p.sky.zenith, out[6]);
            UnpackColour(p.sky.cloud, out[7]);
            Set4(out[8], p.silhouette.enabled ? 1.0f : 0.0f, p.silhouette.threshold, p.silhouette.softness, p.silhouette.wobblePx);
            Set4(out[9], p.silhouette.wobbleHz, 0.0f, 0.0f, 0.0f);
            UnpackColour(p.silhouette.inkColour, out[10]);
            Set4(out[11], p.vignette, timeSeconds, width > 0 ? 1.0f / width : 0.0f, height > 0 ? 1.0f / height : 0.0f);
        }

        uint32_t ClampCompositeParams(CompositeParams& p)
        {
            float* const fields[kCompositeRangeCount] =
            {
                &p.tilt.strength, &p.tilt.focusY, &p.tilt.bandHalfWidth, &p.tilt.maxBlurPx,
                &p.haze.strength, &p.haze.startDistance, &p.haze.scaleDistance, &p.haze.maxBlend,
                &p.sky.cloudAmount, &p.sky.cloudScale, &p.sky.cloudDriftSpeed, &p.sky.cloudEdgeInk, &p.sky.cloudEdgeWidth, &p.sky.depthThreshold,
                &p.silhouette.threshold, &p.silhouette.softness, &p.silhouette.wobblePx, &p.silhouette.wobbleHz,
                &p.vignette,
            };
            uint32_t n = 0;
            const char* first = nullptr;
            for (uint32_t i = 0; i < kCompositeRangeCount; ++i)
            {
                if (ClampToRange(*fields[i], kCompositeRanges[i]))
                {
                    if (first == nullptr)
                        first = kCompositeRanges[i].key;
                    ++n;
                }
            }
            if (n > 0)
                DIA_LOG_WARNING("BGFX", "CompositeParams: %u field(s) out of range were clamped (first: %s)", n, first);
            return n;
        }

        float LinearizeDepth(float d, float n, float f, bool isOrtho, bool homogeneousDepth)
        {
            // Perspective: 2nf / (f + n - (2d-1)(f-n)) (GL range) and nf / (f - d(f-n)) (D3D range)
            // are the same function of the stored d, written here as nf / (n + (1-d)(f-n)) so d = 0
            // and d = 1 land exactly on near and far in float. Ortho differs between the ranges.
            if (isOrtho)
                return homogeneousDepth ? n + (d * 0.5f + 0.5f) * (f - n) : n + d * (f - n);
            return n * f / (n + (1.0f - d) * (f - n));
        }

        bool CameraIsOrthographic(const Dia::Graphics3D::Camera3D& camera)
        {
            return camera.fovYDeg <= 0.0f;
        }

        DepthConvention MakeDepthConvention(const Dia::Graphics3D::Camera3D& camera, bool homogeneousDepth)
        {
            DepthConvention c;
            c.nearZ = camera.nearZ;
            c.farZ = camera.farZ;
            c.ortho = CameraIsOrthographic(camera);
            c.homogeneousDepth = homogeneousDepth;
            return c;
        }

        bool QueryHomogeneousDepth()
        {
            const bgfx::Caps* caps = bgfx::getCaps();
            return caps != nullptr && caps->homogeneousDepth;
        }

        void PackDepthUniform(const DepthConvention& c, float out[4])
        {
            out[0] = c.nearZ;
            out[1] = c.farZ;
            out[2] = c.ortho ? 1.0f : 0.0f;
            out[3] = c.homogeneousDepth ? 1.0f : 0.0f;
        }

        bool PostProcessStack::Init(Dia::Bgfx::ShaderProgram* compositeProgram)
        {
            Shutdown();
            if (compositeProgram == nullptr || !compositeProgram->IsValid())
            {
                DIA_LOG_ERROR("BGFX", "PostProcessStack::Init: composite program is missing or invalid (shaders cooked?)");
                return false;
            }

            for (int i = 0; i < 3; ++i)
            {
                const bgfx::UniformHandle u = bgfx::createUniform(kSamplerNames[i], bgfx::UniformType::Sampler);
                if (!bgfx::isValid(u))
                {
                    Shutdown();
                    return false;
                }
                mSamplerIdx[i] = u.idx;
            }
            const bgfx::UniformHandle pu = bgfx::createUniform("u_postParams", bgfx::UniformType::Vec4);
            if (!bgfx::isValid(pu))
            {
                Shutdown();
                return false;
            }
            mParamsUniformIdx = pu.idx;
            const bgfx::UniformHandle du = bgfx::createUniform("u_depthParams", bgfx::UniformType::Vec4);
            if (!bgfx::isValid(du))
            {
                Shutdown();
                return false;
            }
            mDepthUniformIdx = du.idx;
            const bgfx::UniformHandle ru = bgfx::createUniform("u_postRect", bgfx::UniformType::Vec4);
            if (!bgfx::isValid(ru))
            {
                Shutdown();
                return false;
            }
            mRectUniformIdx = ru.idx;
            for (uint32_t i = 0; i < kCompositeUniformCount; ++i)
            {
                const bgfx::UniformHandle cu = bgfx::createUniform(kCompositeUniformNames[i], bgfx::UniformType::Vec4);
                if (!bgfx::isValid(cu))
                {
                    Shutdown();
                    return false;
                }
                mCompositeUniformIdx[i] = cu.idx;
            }
            mProgram = compositeProgram;
            mInitialised = true;
            return true;
        }

        bool PostProcessStack::AddPass(IPostPass* pass)
        {
            if (pass == nullptr || mPassCount >= kPostProcessMaxPasses)
                return false;
            mPasses[mPassCount++] = pass;
            return true;
        }

        bool PostProcessStack::RemovePass(IPostPass* pass)
        {
            if (pass == nullptr)
                return false;
            size_t out = 0;
            for (size_t i = 0; i < mPassCount; ++i)
                if (mPasses[i] != pass)
                    mPasses[out++] = mPasses[i];
            const bool removed = out != mPassCount;
            for (size_t i = out; i < mPassCount; ++i)
                mPasses[i] = nullptr;
            mPassCount = out;
            return removed;
        }

        bool PostProcessStack::EnsureIntermediate(uint16_t width, uint16_t height)
        {
            if (mIntermediate.ColourTextureIdx() != UINT16_MAX && mIntermediate.Width() == width && mIntermediate.Height() == height)
                return true;
            mIntermediate.Destroy();
            Dia::Bgfx::RenderTargetDesc desc;
            desc.width = width;
            desc.height = height;
            desc.sampleDepth = false;
            if (!mIntermediate.Create(desc))
            {
                if (!mWarnedIntermediate)
                {
                    DIA_LOG_ERROR("BGFX", "PostProcessStack: intermediate target %ux%u could not be created; IPostPass chain skipped", static_cast<unsigned>(width), static_cast<unsigned>(height));
                    mWarnedIntermediate = true;
                }
                return false;
            }
            return true;
        }

        void PostProcessStack::Draw(const Dia::Graphics3D::Camera3D& camera, const Dia::Bgfx::RenderTarget& scene,
                                    const ViewportRect& rect, float timeSeconds)
        {
            const uint16_t W = scene.Width();
            const uint16_t H = scene.Height();
            if (!mInitialised || scene.ColourTextureIdx() == UINT16_MAX || W == 0 || H == 0
                || rect.w == 0 || rect.h == 0
                || static_cast<uint32_t>(rect.x) + rect.w > W || static_cast<uint32_t>(rect.y) + rect.h > H)
            {
                if (mInitialised && !mWarnedBadInput)
                {
                    mWarnedBadInput = true;
                    DIA_LOG_WARNING("BGFX", "PostProcessStack::Draw skipped: scene colour unusable or rect (%u,%u %ux%u) outside %ux%u target",
                                    static_cast<unsigned>(rect.x), static_cast<unsigned>(rect.y), static_cast<unsigned>(rect.w), static_cast<unsigned>(rect.h),
                                    static_cast<unsigned>(W), static_cast<unsigned>(H));
                }
                return;
            }

            DIA_PROFILE_SCOPE("Post.Composite", Dia::Observation::Profile::Category::kDiaGraphics);
            const auto submitStart = std::chrono::steady_clock::now();
            struct MetricPublish
            {
                Dia::Observation::Metric::Gauge* gauge; std::chrono::steady_clock::time_point start;
                ~MetricPublish() { if (gauge) gauge->Set(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count()); }
            } metricPublish{ mMetricMs, submitStart };

            // No passes: the composite goes straight to the final view. With passes it is drawn twice (same
            // params and time, so identical output): into the owned intermediate (what passes sample) and into
            // the final view (so the final target holds the composite and passes draw over it).
            if (mPassCount > 0 && EnsureIntermediate(W, H))
            {
                bgfx::FrameBufferHandle fb;
                fb.idx = mIntermediate.FramebufferIdx();
                bgfx::setViewFrameBuffer(kPostStackIntermediateViewId, fb);
                SubmitComposite(kPostStackIntermediateViewId, camera, scene, rect, timeSeconds);
                SubmitComposite(kPostCompositeViewId, camera, scene, rect, timeSeconds);

                PostInputs inputs;
                inputs.colourTextureIdx = mIntermediate.ColourTextureIdx();
                inputs.depthTextureIdx = scene.DepthTextureIdx();
                inputs.camera = &camera;
                inputs.rect = rect;
                inputs.viewId = kPostCompositeViewId;
                inputs.timeSeconds = timeSeconds;
                // Copy: a pass may RemovePass itself or others from inside Draw.
                IPostPass* passes[kPostProcessMaxPasses];
                const size_t count = mPassCount;
                for (size_t i = 0; i < count; ++i)
                    passes[i] = mPasses[i];
                for (size_t i = 0; i < count; ++i)
                    passes[i]->Draw(inputs);
                return;
            }
            SubmitComposite(kPostCompositeViewId, camera, scene, rect, timeSeconds);
        }

        void PostProcessStack::SubmitComposite(uint16_t viewId, const Dia::Graphics3D::Camera3D& camera,
                                               const Dia::Bgfx::RenderTarget& scene, const ViewportRect& rect, float timeSeconds)
        {
            const uint16_t W = scene.Width();
            const uint16_t H = scene.Height();

            bgfx::VertexLayout layout;
            layout.begin()
                .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
                .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
                .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
                .end();
            if (bgfx::getAvailTransientVertexBuffer(6, layout) < 6)
            {
                if (!mWarnedTransientFull)
                {
                    DIA_LOG_WARNING("BGFX", "PostProcessStack: transient vertex buffer unavailable, composite skipped");
                    mWarnedTransientFull = true;
                }
                return;
            }

            bgfx::TransientVertexBuffer tvb;
            bgfx::allocTransientVertexBuffer(&tvb, 6, layout);
            CompositeVertex* v = reinterpret_cast<CompositeVertex*>(tvb.data);

            // The rect maps to the same rect of the (same-size) target: NDC for position, the
            // matching sub-rect of the scene for uv. v = 0 is the top row; NDC y = +1 is the top.
            const float fw = static_cast<float>(W);
            const float fh = static_cast<float>(H);
            const float x0 = 2.0f * rect.x / fw - 1.0f;
            const float x1 = 2.0f * (rect.x + rect.w) / fw - 1.0f;
            const float y0 = 1.0f - 2.0f * (rect.y + rect.h) / fh; // bottom
            const float y1 = 1.0f - 2.0f * rect.y / fh;            // top
            const float u0 = static_cast<float>(rect.x) / fw;
            const float u1 = static_cast<float>(rect.x + rect.w) / fw;
            const float t0 = static_cast<float>(rect.y) / fh;      // top
            const float t1 = static_cast<float>(rect.y + rect.h) / fh;
            const uint32_t white = 0xFFFFFFFF;
            v[0] = { x0, y0, 0.f, u0, t1, white };
            v[1] = { x1, y0, 0.f, u1, t1, white };
            v[2] = { x1, y1, 0.f, u1, t0, white };
            v[3] = { x0, y0, 0.f, u0, t1, white };
            v[4] = { x1, y1, 0.f, u1, t0, white };
            v[5] = { x0, y1, 0.f, u0, t0, white };

            const float identity[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
            bgfx::setViewTransform(viewId, identity, identity);
            bgfx::setViewRect(viewId, 0, 0, W, H);
            bgfx::setViewClear(viewId, BGFX_CLEAR_NONE);

            const uint32_t samplerFlags = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP
                                        | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT | BGFX_SAMPLER_MIP_POINT;
            // Stage 0 scene colour, 1 scene depth (if sampleable), 2 prev (= scene colour).
            const uint16_t stageTex[3] = { scene.ColourTextureIdx(), scene.DepthTextureIdx(), scene.ColourTextureIdx() };
            for (int s = 0; s < 3; ++s)
            {
                if (stageTex[s] == UINT16_MAX)
                    continue;
                bgfx::UniformHandle u;
                u.idx = mSamplerIdx[s];
                bgfx::TextureHandle t;
                t.idx = stageTex[s];
                bgfx::setTexture(static_cast<uint8_t>(s), u, t, samplerFlags);
            }

            const float paramsVec[4] = { 1.0f, 0.f, 0.f, 0.f }; // exposure 1: pass-through
            bgfx::UniformHandle pu;
            pu.idx = mParamsUniformIdx;
            bgfx::setUniform(pu, paramsVec);

            float depthVec[4];
            PackDepthUniform(MakeDepthConvention(camera, QueryHomogeneousDepth()), depthVec);
            bgfx::UniformHandle du;
            du.idx = mDepthUniformIdx;
            bgfx::setUniform(du, depthVec);

            const float rectVec[4] = { u0, t0, u1, t1 }; // viewport rect in scene uv: tilt-shift clamps its taps to it
            bgfx::UniformHandle ru;
            ru.idx = mRectUniformIdx;
            bgfx::setUniform(ru, rectVec);

            float packed[kCompositeUniformCount][4];
            PackCompositeUniforms(mParams, timeSeconds, W, H, packed);
            for (uint32_t i = 0; i < kCompositeUniformCount; ++i)
            {
                bgfx::UniformHandle cu;
                cu.idx = mCompositeUniformIdx[i];
                bgfx::setUniform(cu, packed[i]);
            }

            bgfx::setVertexBuffer(0, &tvb);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
            bgfx::ProgramHandle program;
            program.idx = mProgram->GetProgramHandle();
            bgfx::submit(viewId, program);
        }

        void PostProcessStack::Shutdown()
        {
            for (uint16_t& idx : mSamplerIdx)
            {
                if (idx != UINT16_MAX)
                {
                    bgfx::UniformHandle u;
                    u.idx = idx;
                    Dia::Bgfx::Destroy(u);
                    idx = UINT16_MAX;
                }
            }
            if (mParamsUniformIdx != UINT16_MAX)
            {
                bgfx::UniformHandle pu;
                pu.idx = mParamsUniformIdx;
                Dia::Bgfx::Destroy(pu);
                mParamsUniformIdx = UINT16_MAX;
            }
            if (mDepthUniformIdx != UINT16_MAX)
            {
                bgfx::UniformHandle du;
                du.idx = mDepthUniformIdx;
                Dia::Bgfx::Destroy(du);
                mDepthUniformIdx = UINT16_MAX;
            }
            if (mRectUniformIdx != UINT16_MAX)
            {
                bgfx::UniformHandle ru;
                ru.idx = mRectUniformIdx;
                Dia::Bgfx::Destroy(ru);
                mRectUniformIdx = UINT16_MAX;
            }
            for (uint16_t& idx : mCompositeUniformIdx)
            {
                if (idx != UINT16_MAX)
                {
                    bgfx::UniformHandle cu;
                    cu.idx = idx;
                    Dia::Bgfx::Destroy(cu);
                    idx = UINT16_MAX;
                }
            }
            mIntermediate.Destroy();
            mProgram = nullptr;
            mInitialised = false;
        }
    } // namespace Bgfx3D
} // namespace Dia
