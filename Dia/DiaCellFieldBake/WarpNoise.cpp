// WarpNoise implementation - integer-hash value noise for domain warp
#include "WarpNoise.h"
#include <cmath>

namespace Dia::CellFieldBake::Detail
{
    float Hash2(int32_t x, int32_t y, uint32_t seed)
    {
        // JS prototype: h = (x * 374761393 + y * 668265263) | 0
        //               h = Math.imul(h ^ (h >>> 13), 1274126177)
        //               return ((h ^ (h >>> 16)) >>> 0) / 4294967296
        // With seed: mix seed into the initial combine
        uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 1911520717u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h = h ^ (h >> 16);
        return static_cast<float>(h) / 4294967296.0f;
    }

    float ValueNoise(float x, float y, uint32_t seed)
    {
        // JS prototype: xi = floor(x), yi = floor(y), xf = x - xi, yf = y - yi
        //               u = xf * xf * (3 - 2 * xf), v = yf * yf * (3 - 2 * yf)
        //               a = hash2(xi, yi), b = hash2(xi+1, yi), c = hash2(xi, yi+1), d = hash2(xi+1, yi+1)
        //               return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v
        const int32_t xi = static_cast<int32_t>(std::floor(x));
        const int32_t yi = static_cast<int32_t>(std::floor(y));
        const float xf = x - static_cast<float>(xi);
        const float yf = y - static_cast<float>(yi);

        const float u = xf * xf * (3.0f - 2.0f * xf);
        const float v = yf * yf * (3.0f - 2.0f * yf);

        const float a = Hash2(xi,     yi,     seed);
        const float b = Hash2(xi + 1, yi,     seed);
        const float c = Hash2(xi,     yi + 1, seed);
        const float d = Hash2(xi + 1, yi + 1, seed);

        return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
    }

    float Fbm2(float x, float y, uint32_t seed)
    {
        // JS prototype:
        // fbm2(x, y) { return 0.6 * vnoise(x, y) + 0.3 * vnoise(x * 2.1 + 17, y * 2.1 + 9) + 0.1 * vnoise(x * 4.3 + 3, y * 4.3 + 41); }
        return 0.6f * ValueNoise(x, y, seed)
             + 0.3f * ValueNoise(x * 2.1f + 17.0f, y * 2.1f + 9.0f, seed)
             + 0.1f * ValueNoise(x * 4.3f + 3.0f, y * 4.3f + 41.0f, seed);
    }
}
