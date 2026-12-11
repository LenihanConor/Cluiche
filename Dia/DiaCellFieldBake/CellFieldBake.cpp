// DiaCellFieldBake implementation
#include "CellFieldBake.h"
#include "WarpNoise.h"

namespace Dia::CellFieldBake
{
    void WarpedPoint(const BakeParams& params, float x, float y, float& wx, float& wy)
    {
        const float amp = params.warpAmplitude;

        // No warp if amplitude is zero
        if (amp == 0.0f)
        {
            wx = x;
            wy = y;
            return;
        }

        // JS prototype warp formula:
        // const f = 0.9, g = 2.9;
        // wx = x + amp * ((fbm2(x * f, y * f) - 0.5) * 2 + 0.35 * (vnoise(x * g + 5.1, y * g) - 0.5) * 2)
        // wy = y + amp * ((fbm2(x * f + 31.7, y * f + 11.3) - 0.5) * 2 + 0.35 * (vnoise(x * g, y * g + 8.3) - 0.5) * 2)

        const float f = 0.9f;
        const float g = 2.9f;
        const uint32_t seed = params.seed;

        // X displacement: coarse (fbm2) + fine (vnoise)
        const float coarseX = Detail::Fbm2(x * f, y * f, seed);
        const float fineX = Detail::ValueNoise(x * g + 5.1f, y * g, seed);
        const float dispX = ((coarseX - 0.5f) * 2.0f) + 0.35f * ((fineX - 0.5f) * 2.0f);

        // Y displacement: coarse (fbm2 with offset) + fine (vnoise with offset)
        const float coarseY = Detail::Fbm2(x * f + 31.7f, y * f + 11.3f, seed);
        const float fineY = Detail::ValueNoise(x * g, y * g + 8.3f, seed);
        const float dispY = ((coarseY - 0.5f) * 2.0f) + 0.35f * ((fineY - 0.5f) * 2.0f);

        wx = x + amp * dispX;
        wy = y + amp * dispY;
    }
}
