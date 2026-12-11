#pragma once

#include <bgfx/bgfx.h>

#include <atomic>

namespace Dia
{
    namespace Bgfx
    {
        // Tracks whether the bgfx context is live. Canvas sets it around bgfx::init / bgfx::shutdown.
        // Modules that render before RenderModule are stopped after it (stop order is the reverse of tick
        // order), so their resource owners can be torn down after bgfx has freed every handle. Destroying
        // a handle on a dead context crashes, so all wrapper teardown goes through Destroy().
        inline std::atomic<bool> gBgfxContextAlive{ false };

        inline bool IsContextAlive() { return gBgfxContextAlive.load(std::memory_order_acquire); }

        // bgfx::destroy that is a no-op once the context has been shut down (bgfx already freed the handle).
        template <typename THandle>
        inline void Destroy(THandle handle)
        {
            if (IsContextAlive())
                bgfx::destroy(handle);
        }
    } // namespace Bgfx
} // namespace Dia
