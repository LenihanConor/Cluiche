#pragma once
#include <cstdint>

namespace CluicheTest {

// RenderPU -> SimPU result of the RenderTarget3D GPU sequence. Plain data: one FrameStream value.
struct RenderTarget3DResult
{
    uint32_t phase       = 0;      // RenderTarget3DRenderModule::Phase reached
    bool     finished    = false;  // the whole sequence ran to the end
    bool     failed      = false;  // a render-side check failed (see log channel CluicheTest)
    // Individual render-side checks (valid once finished).
    bool     redirectOk  = false;  // AC3: target holds mesh colour at the mesh probe and clear colour at the clear probe
    bool     noPresentOk = false;  // AC3: with present off the target still holds the mesh
    bool     resizeOk    = false;  // AC10: target Width/Height tracked every resize
    bool     bytesOk     = false;  // AC10: ByteSize stable for a repeated size and after returning to the start size
    bool     afterOk     = false;  // AC8/AC10: target read directly after the resizes still holds the mesh
    bool     passOk      = false;  // Feature F: post pass load / SetPassParams / SetPassEnabled calls succeeded
    uint32_t resizes     = 0;
    // Render -> sim request: draw the scene with the alternate look (very bright ambient, no light) while
    // the present is off, so a leak of the current scene onto the backbuffer is distinguishable from the
    // stale pixels the backbuffer keeps when nothing clears or draws it.
    bool     altLook     = false;
};

} // namespace CluicheTest
