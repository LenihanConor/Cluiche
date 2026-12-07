#include "DiaBgfx3D/SpriteInstanceRenderer.h"

namespace Dia
{
    namespace Bgfx3D
    {
        bool SpriteInstanceRenderer::Init()
        {
            bool ok = true;
            for (InstanceBuffer& b : mBuffers)
            {
                ok = b.Init(static_cast<uint32_t>(sizeof(SpriteInstance))) && ok;
            }
            return ok;
        }

        void SpriteInstanceRenderer::Shutdown()
        {
            for (InstanceBuffer& b : mBuffers)
            {
                b.Shutdown();
            }
        }

        bool SpriteInstanceRenderer::SetStaticInstances(SpriteLayer layer, const SpriteInstance* instances, uint32_t count)
        {
            // Validation, warning log and GPU upload are InstanceBuffer's; a rejected call keeps the previous set.
            return Buffer(layer).SetStatic(instances, count);
        }

        uint32_t SpriteInstanceRenderer::StaticCount(SpriteLayer layer) const
        {
            return Buffer(layer).StaticCount();
        }
    } // namespace Bgfx3D
} // namespace Dia
