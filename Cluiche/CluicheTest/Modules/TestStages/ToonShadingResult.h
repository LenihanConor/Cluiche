#pragma once
#include <cstdint>

namespace CluicheTest {

// RenderPU -> SimPU status of the ToonShading stage's full-screen pass. Plain data: one FrameStream value.
struct ToonShadingResult
{
    bool     ready  = false;   // shader program loaded and the first frames drawn
    bool     failed = false;   // program load failed (see log channel CluicheTest)
    uint32_t frames = 0;       // frames the field was drawn
};

} // namespace CluicheTest
