////////////////////////////////////////////////////////////////////////////////
// Filename: PostPassRunner.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/PostPassRunner.h"

#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>

namespace Dia
{
    namespace Bgfx3D
    {
        namespace
        {
            struct PassVertex { float x, y, z, u, v; uint32_t abgr; };
            const char* const kSamplerNames[3] = { "s_sceneColour", "s_sceneDepth", "s_prev" };
        }

        bool PostPassRunner::Init()
        {
            if (mInitialised)
                return true;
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
            mInitialised = true;
            return true;
        }

        bool PostPassRunner::RegisterProgram(Dia::Core::StringCRC name, Dia::Bgfx::ShaderProgram* program)
        {
            if (program == nullptr || mProgramCount >= kPostPassMaxPrograms)
                return false;
            mProgramNames[mProgramCount] = name;
            mPrograms[mProgramCount] = program;
            ++mProgramCount;
            return true;
        }

        Dia::Bgfx::ShaderProgram* PostPassRunner::FindProgram(Dia::Core::StringCRC name) const
        {
            for (size_t i = 0; i < mProgramCount; ++i)
                if (mProgramNames[i] == name)
                    return mPrograms[i];
            return nullptr;
        }

        bool PostPassRunner::EnsureTargets(uint16_t width, uint16_t height, bool hdr)
        {
            for (Dia::Bgfx::RenderTarget& t : mPing)
            {
                if (t.Width() == width && t.Height() == height && t.ColourTextureIdx() != UINT16_MAX && mPingHdr == hdr)
                    continue;
                Dia::Bgfx::RenderTargetDesc desc;
                desc.width = width;
                desc.height = height;
                desc.hdrColour = hdr;
                desc.sampleDepth = false;
                if (!t.Create(desc))
                    return false;
                ++mTargetCreates;
            }
            mPingHdr = hdr;
            return true;
        }

        uint16_t PostPassRunner::Run(const PostPlan& plan, const Dia::Bgfx::RenderTarget& sceneTarget,
                                     uint16_t width, uint16_t height, bool hdr)
        {
            if (!mInitialised || plan.stepCount == 0 || width == 0 || height == 0)
                return UINT16_MAX;

            auto fail = [this](const char* what) -> uint16_t
            {
                if (!mWarned)
                {
                    mWarned = true;
                    DIA_LOG_ERROR("BGFX", "PostPassRunner: %s; presenting the scene colour unchanged", what);
                }
                return UINT16_MAX;
            };

            if (!EnsureTargets(width, height, hdr))
                return fail("could not create the post ping-pong targets");

            bgfx::VertexLayout layout;
            layout.begin()
                .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
                .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
                .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
                .end();
            if (bgfx::getAvailTransientVertexBuffer(static_cast<uint32_t>(6 * plan.stepCount), layout) < 6 * plan.stepCount)
                return fail("transient vertex buffer unavailable");

            const uint32_t samplerFlags = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP
                                        | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT | BGFX_SAMPLER_MIP_POINT;
            const float identity[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
            const uint32_t white = 0xFFFFFFFF;

            auto texIdx = [&](PostSource s) -> uint16_t
            {
                switch (s)
                {
                    case PostSource::SceneColour: return sceneTarget.ColourTextureIdx();
                    case PostSource::SceneDepth:  return sceneTarget.DepthTextureIdx();
                    case PostSource::PingA:       return mPing[0].ColourTextureIdx();
                    case PostSource::PingB:       return mPing[1].ColourTextureIdx();
                }
                return UINT16_MAX;
            };

            // Resolve every program first so a missing one fails before anything is submitted.
            for (size_t k = 0; k < plan.stepCount; ++k)
            {
                Dia::Bgfx::ShaderProgram* prog = FindProgram(plan.steps[k].program);
                if (prog == nullptr || !prog->IsValid())
                    return fail("a post pass program is not loaded");
            }

            for (size_t k = 0; k < plan.stepCount; ++k)
            {
                DIA_PROFILE_SCOPE("bgfx.post_pass", Dia::Observation::Profile::Category::kDiaGraphics);

                const PostStep& step = plan.steps[k];
                Dia::Bgfx::ShaderProgram* prog = FindProgram(step.program);

                bgfx::TransientVertexBuffer tvb;
                bgfx::allocTransientVertexBuffer(&tvb, 6, layout);
                PassVertex* v = reinterpret_cast<PassVertex*>(tvb.data);
                v[0] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
                v[1] = {  1.f, -1.f, 0.f, 1.f, 1.f, white };
                v[2] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
                v[3] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
                v[4] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
                v[5] = { -1.f,  1.f, 0.f, 0.f, 0.f, white };

                bgfx::FrameBufferHandle fb;
                fb.idx = (step.target == PostSource::PingA ? mPing[0] : mPing[1]).FramebufferIdx();
                bgfx::setViewFrameBuffer(step.viewId, fb);
                bgfx::setViewTransform(step.viewId, identity, identity);
                bgfx::setViewRect(step.viewId, 0, 0, width, height);
                bgfx::setViewClear(step.viewId, BGFX_CLEAR_NONE);

                // Stage 0 scene colour, 1 scene depth (if sampleable), 2 prev.
                const PostSource prevSource = (k == 0) ? PostSource::SceneColour : plan.steps[k - 1].target;
                const uint16_t stageTex[3] =
                {
                    texIdx(PostSource::SceneColour),
                    texIdx(PostSource::SceneDepth),
                    texIdx(prevSource),
                };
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

                // Re-read every frame from the plan (AC 5): a changed parameter needs no reload.
                const float paramsVec[4] = { step.params.exposure, 0.f, 0.f, 0.f };
                bgfx::UniformHandle pu;
                pu.idx = mParamsUniformIdx;
                bgfx::setUniform(pu, paramsVec);

                bgfx::setVertexBuffer(0, &tvb);
                bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
                bgfx::ProgramHandle program;
                program.idx = prog->GetProgramHandle();
                bgfx::submit(step.viewId, program);
            }

            return texIdx(plan.presentSource);
        }

        void PostPassRunner::Shutdown()
        {
            for (Dia::Bgfx::RenderTarget& t : mPing)
                t.Destroy();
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
            mProgramCount = 0;
            mInitialised = false;
        }
    } // namespace Bgfx3D
} // namespace Dia
