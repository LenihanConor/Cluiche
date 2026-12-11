////////////////////////////////////////////////////////////////////////////////
// Filename: SceneTargetPresent.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/SceneTargetPresent.h"

#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaObservation/Log/DiaLog.h>
#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>

namespace Dia
{
    namespace Bgfx3D
    {
        namespace
        {
            // Matches the vs_sprite input layout (position, uv, colour).
            struct PresentVertex { float x, y, z, u, v; uint32_t abgr; };
        }

        SceneTargetPresent::~SceneTargetPresent()
        {
            // Shutdown() must run before bgfx::shutdown; nothing to destroy here on a dead context.
        }

        bool SceneTargetPresent::Init(Dia::Bgfx::ShaderProgram* blitProgram)
        {
            Shutdown();
            if (blitProgram == nullptr || !blitProgram->IsValid())
                return false;

            bgfx::UniformHandle sampler = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);
            if (!bgfx::isValid(sampler))
                return false;

            mProgram = blitProgram;
            mSamplerIdx = sampler.idx;
            mInitialised = true;
            return true;
        }

        void SceneTargetPresent::Submit(uint16_t viewId, uint16_t colourTextureIdx, uint16_t width, uint16_t height)
        {
            if (!mInitialised || colourTextureIdx == UINT16_MAX || width == 0 || height == 0)
                return;

            bgfx::VertexLayout layout;
            layout.begin()
                .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
                .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
                .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
                .end();

            if (bgfx::getAvailTransientVertexBuffer(6, layout) < 6)
            {
                // Without the present the scene target never reaches the backbuffer: say so, once.
                if (!mWarnedTransientFull)
                {
                    DIA_LOG_WARNING("BGFX", "SceneTargetPresent: transient vertex buffer unavailable, scene present skipped");
                    mWarnedTransientFull = true;
                }
                return;
            }

            bgfx::TransientVertexBuffer tvb;
            bgfx::allocTransientVertexBuffer(&tvb, 6, layout);
            PresentVertex* v = reinterpret_cast<PresentVertex*>(tvb.data);
            const uint32_t white = 0xFFFFFFFF;
            // v = 0 is the top row of the texture; NDC y = +1 is the top of the view.
            v[0] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
            v[1] = {  1.f, -1.f, 0.f, 1.f, 1.f, white };
            v[2] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
            v[3] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
            v[4] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
            v[5] = { -1.f,  1.f, 0.f, 0.f, 0.f, white };

            const float identity[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
            bgfx::setViewTransform(viewId, identity, identity);
            bgfx::setViewRect(viewId, 0, 0, width, height);
            bgfx::setViewClear(viewId, BGFX_CLEAR_NONE);

            bgfx::UniformHandle sampler;
            sampler.idx = mSamplerIdx;
            bgfx::TextureHandle tex;
            tex.idx = colourTextureIdx;
            const uint32_t samplerFlags = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP
                                        | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT | BGFX_SAMPLER_MIP_POINT;

            bgfx::setVertexBuffer(0, &tvb);
            bgfx::setTexture(0, sampler, tex, samplerFlags);
            // Colour writes only: no depth test/write, no blend, no culling.
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
            bgfx::ProgramHandle program;
            program.idx = mProgram->GetProgramHandle();
            bgfx::submit(viewId, program);
        }

        void SceneTargetPresent::Shutdown()
        {
            if (mSamplerIdx != UINT16_MAX)
            {
                bgfx::UniformHandle sampler;
                sampler.idx = mSamplerIdx;
                Dia::Bgfx::Destroy(sampler);
                mSamplerIdx = UINT16_MAX;
            }
            mProgram = nullptr;
            mInitialised = false;
        }
    } // namespace Bgfx3D
} // namespace Dia
