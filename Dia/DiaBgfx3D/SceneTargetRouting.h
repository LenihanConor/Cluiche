////////////////////////////////////////////////////////////////////////////////
// Filename: SceneTargetRouting.h
//
// Routes the Canvas3D scene views (0 bg-clear, 2 mesh, 3 debug3D and, when
// asked, the CellField view 8) into a RenderTarget, or back to the backbuffer
// when the target is null. View 1 (shadow, own framebuffer) and views 4-7
// (entity, debug2D, UI, ImGui) are never touched.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstdint>

namespace Dia { namespace Bgfx { class RenderTarget; } }

namespace Dia
{
    namespace Bgfx3D
    {
        class SceneTargetRouting
        {
        public:
            // Setter seam: (viewId, framebufferIdx). Default forwards to bgfx::setViewFrameBuffer.
            using SetViewFrameBufferFn = void (*)(uint16_t viewId, uint16_t framebufferIdx);

            static constexpr uint16_t kInvalidFramebuffer = UINT16_MAX; // == bgfx::kInvalidHandle

            // Routes views 0, 2, 3 (and cellFieldViewId when routeCellField) to the target's
            // framebuffer, or to the invalid handle (backbuffer) when target is null or has
            // no framebuffer. Returns the number of setter calls made.
            static unsigned int Apply(Dia::Bgfx::RenderTarget* target,
                                      bool routeCellField,
                                      uint16_t cellFieldViewId,
                                      SetViewFrameBufferFn setter = nullptr);

            // Routes extra scene views (the pipeline's decal/cutout/particles/translucent layer views)
            // the same way as Apply: to the target's framebuffer, or the backbuffer when null. Returns
            // the number of setter calls made (== count).
            static unsigned int ApplyViews(Dia::Bgfx::RenderTarget* target,
                                           const uint16_t* viewIds,
                                           unsigned int count,
                                           SetViewFrameBufferFn setter = nullptr);

            // Resizes the target when its size differs from (width, height). Returns true when
            // a resize was performed and succeeded; false when nothing to do or it failed
            // (failure is logged on channel BGFX).
            static bool SyncSize(Dia::Bgfx::RenderTarget* target, uint16_t width, uint16_t height);

            // Returns nullptr if target is null or has an invalid framebuffer (Width() == 0),
            // otherwise returns target. Used to decide whether to route to a target or backbuffer.
            static Dia::Bgfx::RenderTarget* EffectiveSceneTarget(Dia::Bgfx::RenderTarget* target);
        };
    } // namespace Bgfx3D
} // namespace Dia
