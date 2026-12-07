////////////////////////////////////////////////////////////////////////////////
// Filename: SpriteInstanceRenderer.h
//
// Instanced sprite renderer (Feature B). This revision: the static-set API only,
// built on InstanceBuffer (one per layer). Atlas, shaders, drawing and the dynamic
// path are later tasks.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include "DiaBgfx3D/InstanceBuffer.h"
#include "DiaBgfx3D/SpriteInstance.h"

namespace Dia
{
    namespace Bgfx3D
    {
        class SpriteInstanceRenderer
        {
        public:
            SpriteInstanceRenderer() = default;
            ~SpriteInstanceRenderer() { Shutdown(); }
            SpriteInstanceRenderer(const SpriteInstanceRenderer&) = delete;
            SpriteInstanceRenderer& operator=(const SpriteInstanceRenderer&) = delete;

            // Fixes the stride (sizeof(SpriteInstance)) on both layers. Does not touch bgfx.
            bool Init();
            void Shutdown();

            // Replaces the layer's static set. count == 0 clears it (returns true). A null
            // pointer with count > 0, or count > kMaxInstances, returns false with a warning
            // and keeps the previous set.
            bool SetStaticInstances(SpriteLayer layer, const SpriteInstance* instances, uint32_t count);

            uint32_t StaticCount(SpriteLayer layer) const;

        private:
            InstanceBuffer&       Buffer(SpriteLayer layer)       { return mBuffers[static_cast<uint32_t>(layer)]; }
            const InstanceBuffer& Buffer(SpriteLayer layer) const { return mBuffers[static_cast<uint32_t>(layer)]; }

            InstanceBuffer mBuffers[2];
        };
    } // namespace Bgfx3D
} // namespace Dia
