////////////////////////////////////////////////////////////////////////////////
// Filename: UIOverlayRenderer.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx/Renderers/UIOverlayRenderer.h"
#include "DiaBgfx/Resources/BgfxTextureHandle.h"
#include "DiaBgfx/Resources/ShaderProgram.h"

#include <DiaUI/UIDataBuffer.h>
#include <DiaCore/Core/Assert.h>
#include <DiaObservation/Log/DiaLog.h>

#include <bgfx/bgfx.h>
#include <bx/math.h>

namespace Dia
{
    namespace Bgfx
    {
        // Fullscreen quad vertex: position in NDC [-1,1] + texcoord
        struct UIVertex
        {
            float x, y;
            float u, v;
        };

        static bgfx::VertexLayout sUILayout;
        static bool               sUILayoutInit = false;

        static bgfx::UniformHandle sUITexSampler = BGFX_INVALID_HANDLE;

        static void EnsureUILayout()
        {
            if (sUILayoutInit)
                return;
            sUILayout.begin()
                .add(bgfx::Attrib::Position,  2, bgfx::AttribType::Float)
                .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
                .end();
            sUILayoutInit = true;
            if (!bgfx::isValid(sUITexSampler))
                sUITexSampler = bgfx::createUniform("s_uiOverlay", bgfx::UniformType::Sampler);
        }

        UIOverlayRenderer::UIOverlayRenderer(unsigned short viewId, ShaderProgram* uiProgram)
            : mViewId(viewId)
            , mUiProgram(uiProgram)
            , mCanvasSize(1.0f, 1.0f)
        {
            EnsureUILayout();
        }

        UIOverlayRenderer::~UIOverlayRenderer() = default; // ~BgfxTextureHandle destroys the bgfx texture

        void UIOverlayRenderer::SetDynTexUpdateCounter(uint32_t* counter)
        {
            mUpdateCounter = counter;
            if (mTexture)
                mTexture->SetUpdateCounter(counter);
        }

        void UIOverlayRenderer::OnCanvasSizeChanged(const Dia::Maths::Vector2D& size)
        {
            mCanvasSize = size;

            // Recreate texture at new size
            mTexture.reset();

            const uint16_t w = static_cast<uint16_t>(size.X());
            const uint16_t h = static_cast<uint16_t>(size.Y());
            if (w == 0 || h == 0)
                return;

            std::unique_ptr<BgfxTextureHandle> tex(new BgfxTextureHandle(Dia::Core::StringCRC("UIOverlayTexture")));
            if (!tex->CreateDynamic(w, h, TextureFormat::RGBA8, 0))
            {
                DIA_LOG_ERROR("DiaBgfx", "UIOverlayRenderer: failed to create overlay texture (%ux%u)", w, h);
                return;
            }
            tex->SetUpdateCounter(mUpdateCounter);
            mTexture = std::move(tex);
        }

        void UIOverlayRenderer::Composite(const Dia::UI::UIDataBuffer& buffer)
        {
            if (!mUiProgram || !mUiProgram->IsValid())
                return;

            if (buffer.GetBufferSize() <= 0)
                return;

            const uint16_t w = static_cast<uint16_t>(mCanvasSize.X());
            const uint16_t h = static_cast<uint16_t>(mCanvasSize.Y());
            if (w == 0 || h == 0)
                return;

            // Lazy-create texture on first Composite if OnCanvasSizeChanged was not called yet
            if (!mTexture)
            {
                std::unique_ptr<BgfxTextureHandle> tex(new BgfxTextureHandle(Dia::Core::StringCRC("UIOverlayTexture")));
                if (!tex->CreateDynamic(w, h, TextureFormat::RGBA8, 0))
                {
                    DIA_LOG_ERROR("DiaBgfx", "UIOverlayRenderer: failed to lazy-create overlay texture");
                    return;
                }
                tex->SetUpdateCounter(mUpdateCounter);
                mTexture = std::move(tex);
            }

            const size_t dataSize = static_cast<size_t>(buffer.GetBufferSize());
            mTexture->Update(0, 0, w, h, buffer.GetBuffer(), dataSize);

            // Draw fullscreen quad in view-space
            bgfx::setViewRect(mViewId, 0, 0, w, h);
            bgfx::setViewClear(mViewId, BGFX_CLEAR_NONE);

            // NDC quad (top-left origin after ortho)
            float ortho[16];
            bx::mtxOrtho(ortho, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f,
                         0.0f, bgfx::getCaps()->homogeneousDepth);
            bgfx::setViewTransform(mViewId, nullptr, ortho);

            UIVertex verts[4] = {
                { 0.0f, 0.0f, 0.0f, 0.0f },
                { 1.0f, 0.0f, 1.0f, 0.0f },
                { 1.0f, 1.0f, 1.0f, 1.0f },
                { 0.0f, 1.0f, 0.0f, 1.0f },
            };

            if (bgfx::getAvailTransientVertexBuffer(4, sUILayout) < 4 ||
                bgfx::getAvailTransientIndexBuffer(6) < 6)
                return;

            bgfx::TransientVertexBuffer tvb;
            bgfx::TransientIndexBuffer  tib;
            bgfx::allocTransientVertexBuffer(&tvb, 4, sUILayout);
            bgfx::allocTransientIndexBuffer(&tib, 6);

            bx::memCopy(tvb.data, verts, sizeof(verts));
            auto* idx = reinterpret_cast<uint16_t*>(tib.data);
            idx[0] = 0; idx[1] = 1; idx[2] = 2;
            idx[3] = 0; idx[4] = 2; idx[5] = 3;

            bgfx::setVertexBuffer(0, &tvb);
            bgfx::setIndexBuffer(&tib);
            bgfx::setTexture(0, sUITexSampler, bgfx::TextureHandle{ mTexture->GetBgfxHandleIdx() });
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                           BGFX_STATE_BLEND_ALPHA);

            bgfx::submit(mViewId, bgfx::ProgramHandle{ mUiProgram->GetProgramHandle() });
        }

    } // namespace Bgfx
} // namespace Dia
