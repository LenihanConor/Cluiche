////////////////////////////////////////////////////////////////////////////////
// Filename: UIOverlayRenderer.h
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaUI/IUIRenderOverlay.h>
#include <DiaMaths/Vector/Vector2D.h>

#include <memory>
#include <stdint.h>

namespace Dia
{
    namespace Bgfx
    {
        class ShaderProgram;
        class BgfxTextureHandle;

        // Implements IUIRenderOverlay using a bgfx 2D texture and a fullscreen quad.
        // Receives RGBA pixel data from UIDataBuffer and composites it as an overlay.
        class UIOverlayRenderer : public Dia::UI::IUIRenderOverlay
        {
        public:
            UIOverlayRenderer(unsigned short viewId, ShaderProgram* uiProgram);
            ~UIOverlayRenderer() override;

            void OnCanvasSizeChanged(const Dia::Maths::Vector2D& size) override;
            void Composite(const Dia::UI::UIDataBuffer& buffer) override;

            // Optional dynamic-texture update counter (see BgfxTextureHandle::SetUpdateCounter). Applied to the
            // current overlay texture and to every one created later. Borrowed; render thread only.
            void SetDynTexUpdateCounter(uint32_t* counter);
            uint32_t* GetDynTexUpdateCounter() const { return mUpdateCounter; }

        private:
            unsigned short       mViewId;
            ShaderProgram*       mUiProgram;     // not owned
            std::unique_ptr<BgfxTextureHandle> mTexture; // null until first Composite / OnCanvasSizeChanged
            Dia::Maths::Vector2D mCanvasSize;
            uint32_t*            mUpdateCounter = nullptr; // not owned

            UIOverlayRenderer(const UIOverlayRenderer&) = delete;
            UIOverlayRenderer& operator=(const UIOverlayRenderer&) = delete;
        };

    } // namespace Bgfx
} // namespace Dia
