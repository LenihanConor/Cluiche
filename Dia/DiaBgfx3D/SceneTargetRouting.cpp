////////////////////////////////////////////////////////////////////////////////
// Filename: SceneTargetRouting.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/SceneTargetRouting.h"

#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaObservation/Log/DiaLog.h>
#include <bgfx/bgfx.h>

namespace Dia
{
    namespace Bgfx3D
    {
        namespace
        {
            void DefaultSetter(uint16_t viewId, uint16_t framebufferIdx)
            {
                bgfx::FrameBufferHandle fb;
                fb.idx = framebufferIdx;
                bgfx::setViewFrameBuffer(viewId, fb);
            }
        }

        unsigned int SceneTargetRouting::Apply(Dia::Bgfx::RenderTarget* target,
                                               bool routeCellField,
                                               uint16_t cellFieldViewId,
                                               SetViewFrameBufferFn setter)
        {
            if (!setter)
                setter = &DefaultSetter;

            const uint16_t fb = target ? target->FramebufferIdx() : kInvalidFramebuffer;

            unsigned int calls = 0;
            setter(0, fb);  ++calls;   // bg-clear
            setter(2, fb);  ++calls;   // mesh
            setter(3, fb);  ++calls;   // debug 3D
            if (routeCellField)
            {
                setter(cellFieldViewId, fb);
                ++calls;
            }
            return calls;
        }

        unsigned int SceneTargetRouting::ApplyViews(Dia::Bgfx::RenderTarget* target,
                                                    const uint16_t* viewIds,
                                                    unsigned int count,
                                                    SetViewFrameBufferFn setter)
        {
            if (!setter)
                setter = &DefaultSetter;
            if (viewIds == nullptr)
                return 0;

            const uint16_t fb = target ? target->FramebufferIdx() : kInvalidFramebuffer;
            for (unsigned int i = 0; i < count; ++i)
                setter(viewIds[i], fb);
            return count;
        }

        bool SceneTargetRouting::SyncSize(Dia::Bgfx::RenderTarget* target, uint16_t width, uint16_t height)
        {
            if (!target || (target->Width() == width && target->Height() == height))
                return false;

            if (!target->Resize(width, height))
            {
                DIA_LOG_WARNING("BGFX", "SceneTargetRouting: scene target resize to %ux%u failed", width, height);
                return false;
            }
            return true;
        }

        Dia::Bgfx::RenderTarget* SceneTargetRouting::EffectiveSceneTarget(Dia::Bgfx::RenderTarget* target)
        {
            if (!target || target->Width() == 0)
                return nullptr;
            return target;
        }
    } // namespace Bgfx3D
} // namespace Dia
