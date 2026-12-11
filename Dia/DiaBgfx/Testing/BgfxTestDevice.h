////////////////////////////////////////////////////////////////////////////////
// Filename: BgfxTestDevice.h
//
// Headless bgfx device for tests. Creates a never-shown Win32 window (bgfx
// cannot init D3D11 with a null window handle) and runs bgfx single-threaded
// (renderFrame before init) so bgfx::frame() renders inline.
//
// Usage from a ::testing::Test fixture:
//   void SetUp() override { if (!mDevice.Init()) GTEST_SKIP() << mDevice.FailureReason(); }
//   void TearDown() override { mDevice.Shutdown(); }
// Tests must destroy every bgfx resource before TearDown runs.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <bgfx/bgfx.h>
#include <DiaBgfx/BgfxContext.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace Dia
{
    namespace Bgfx
    {
        namespace Testing
        {
            class BgfxTestDevice
            {
            public:
                BgfxTestDevice() = default;
                ~BgfxTestDevice() { Shutdown(); }

                BgfxTestDevice(const BgfxTestDevice&) = delete;
                BgfxTestDevice& operator=(const BgfxTestDevice&) = delete;

                // Returns true when a device is up. Safe to call twice.
                bool Init()
                {
                    if (mInitialised)
                        return true;

                    mWindow = CreateWindowExA(0, "STATIC", "bgfx-test", WS_OVERLAPPED,
                                              0, 0, 64, 64, nullptr, nullptr,
                                              GetModuleHandle(nullptr), nullptr);
                    if (mWindow == nullptr)
                    {
                        mFailureReason = "CreateWindowExA failed";
                        return false;
                    }

                    bgfx::renderFrame(); // single-threaded mode: frame() renders inline

                    bgfx::Init init;
                    init.type = bgfx::RendererType::Direct3D11;
                    init.platformData.nwh = mWindow;
                    init.resolution.width = 64;
                    init.resolution.height = 64;
                    init.resolution.reset = BGFX_RESET_NONE;

                    if (!bgfx::init(init))
                    {
                        mFailureReason = "bgfx::init failed (no usable GPU / D3D11 device)";
                        DestroyWindow(mWindow);
                        mWindow = nullptr;
                        return false;
                    }

                    Dia::Bgfx::gBgfxContextAlive.store(true, std::memory_order_release);
                    mInitialised = true;
                    return true;
                }

                // Destroy every bgfx resource first; this shuts bgfx down then the window.
                void Shutdown()
                {
                    if (mInitialised)
                    {
                        Dia::Bgfx::gBgfxContextAlive.store(false, std::memory_order_release);
                        bgfx::shutdown();
                        mInitialised = false;
                    }
                    if (mWindow != nullptr)
                    {
                        DestroyWindow(mWindow);
                        mWindow = nullptr;
                    }
                }

                bool IsAvailable() const { return mInitialised; }
                const char* FailureReason() const { return mFailureReason; }

                // Pump frames so bgfx flushes deferred resource destruction.
                static void PumpFrames(unsigned int count = 4)
                {
                    for (unsigned int i = 0; i < count; ++i)
                        bgfx::frame();
                }

            private:
                HWND        mWindow = nullptr;
                bool        mInitialised = false;
                const char* mFailureReason = "";
            };
        } // namespace Testing
    } // namespace Bgfx
} // namespace Dia
