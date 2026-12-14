#pragma once

// Test helper: synthetic hex-grid worlds (Small 66x42, Standard 80x52, Large 104x64 cells) built from a
// self-contained integer hash (no std::rand, no DiaCellFieldBake noise), plus the pinned whole-world goldens.
// Header-only; no CoW dependency. Changing the builder output moves every golden hash.

#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace Dia::CellFieldBake::Testing
{
struct SizeDef { const char* name; uint32_t w, h; };
inline constexpr SizeDef kSmall{ "Small", 66, 42 };
inline constexpr SizeDef kStandard{ "Standard", 80, 52 };
inline constexpr SizeDef kLarge{ "Large", 104, 64 };

// Large uses the default T=14 (see timing note in the task report).
inline constexpr float kT = 14.0f;

inline uint32_t Mix(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu ^ (c + 0x165667B1u) * 0xC2B2AE35u ^ (d + 0x27D4EB2Fu) * 0x9E3779B1u;
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    return h;
}
inline float Lattice(int32_t x, int32_t y, uint32_t seed, uint32_t salt) { return static_cast<float>(Mix(static_cast<uint32_t>(x), static_cast<uint32_t>(y), seed, salt) & 0xFFFFu) / 65535.0f; }

// Low-frequency value noise in 0..1 over cell indices, lattice spacing `period` cells.
inline float ValueNoise(uint32_t col, uint32_t row, float period, uint32_t seed, uint32_t salt)
{
    const float fx = static_cast<float>(col) / period, fy = static_cast<float>(row) / period;
    const int32_t ix = static_cast<int32_t>(fx), iy = static_cast<int32_t>(fy);
    float tx = fx - static_cast<float>(ix), ty = fy - static_cast<float>(iy);
    tx = tx * tx * (3.0f - 2.0f * tx); ty = ty * ty * (3.0f - 2.0f * ty);
    const float a = Lattice(ix, iy, seed, salt), b = Lattice(ix + 1, iy, seed, salt);
    const float c = Lattice(ix, iy + 1, seed, salt), d = Lattice(ix + 1, iy + 1, seed, salt);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}

struct World
{
    uint32_t w, h;
    HexTestGrid grid;
    HexFlatTopOddQOwner owner;
    std::vector<uint8_t> prim, sec;
    std::vector<float> layer[4];
    const float* layers[4];
    float outside[4] = { 0.0f, 10.0f, -5.0f, 1.0f };
    BakeInputs inputs;
    BakeParams params;

    // Deterministic change to `count` distinct cells (class and scalar), returned as ids in pick order.
    // `salt` varies the pick. clusterSpan 0 scatters over the whole world; otherwise picks inside a
    // clusterSpan x clusterSpan cell block (origin from salt) so a rebake stays local.
    // Edits the owned arrays in place, so `inputs` stays valid.
    std::vector<uint16_t> ChangeCells(uint32_t count, uint32_t salt = 1, uint32_t clusterSpan = 0)
    {
        const uint32_t span = clusterSpan == 0 ? 0 : std::min(clusterSpan, std::min(w, h));
        const uint32_t n = span == 0 ? w * h : span * span;
        const uint32_t ox = span == 0 ? 0 : Mix(salt, 11u, 0u, w) % (w - span + 1);
        const uint32_t oy = span == 0 ? 0 : Mix(salt, 13u, 0u, h) % (h - span + 1);
        count = std::min(count, n);
        std::vector<uint16_t> ids;
        std::vector<uint8_t> taken(n, 0);
        for (uint32_t k = 0; ids.size() < count && k < n * 8u; ++k)
        {
            const uint32_t pick = Mix(k, salt, 0xC0FFEEu, w * 131u + h) % n;
            if (taken[pick]) continue;
            taken[pick] = 1;
            const uint32_t id = span == 0 ? pick : (oy + pick / span) * w + (ox + pick % span);
            ids.push_back(static_cast<uint16_t>(id));
        }
        for (uint16_t id : ids)
        {
            prim[id] = static_cast<uint8_t>((prim[id] + 1) % 3);
            sec[id] = static_cast<uint8_t>((sec[id] + 3) % 8);
            layer[0][id] += 75.0f;
            layer[2][id] = 100.0f - layer[2][id];
        }
        return ids;
    }

    World(const SizeDef& s, uint32_t seed, float t = kT) : w(s.w), h(s.h), grid(s.w, s.h), owner(s.w, s.h)
    {
        const size_t n = static_cast<size_t>(w) * h;
        prim.resize(n); sec.resize(n);
        for (auto& l : layer) l.resize(n);
        for (uint32_t r = 0; r < h; ++r)
        {
            for (uint32_t c = 0; c < w; ++c)
            {
                const size_t i = static_cast<size_t>(r) * w + c;
                const float land = ValueNoise(c, r, 12.0f, seed, 1);
                uint8_t p = 0;                                       // 0 land, 1 ocean, 2 lake
                if (land < 0.38f) p = 1;
                else if (ValueNoise(c, r, 6.0f, seed, 2) > 0.78f) p = 2;
                prim[i] = p;
                sec[i] = (p == 0) ? static_cast<uint8_t>(std::min(7.0f, ValueNoise(c, r, 8.0f, seed, 3) * 8.0f)) : 0;
                const float fu = static_cast<float>(c) / static_cast<float>(w), fv = static_cast<float>(r) / static_cast<float>(h);
                layer[0][i] = 500.0f * fu + 250.0f * fv + 120.0f * ValueNoise(c, r, 7.0f, seed, 4);     // elevation-like
                layer[1][i] = 20.0f - 30.0f * fv + 6.0f * ValueNoise(c, r, 9.0f, seed, 5);              // temperature-like
                layer[2][i] = ValueNoise(c, r, 5.0f, seed, 6) * 100.0f;                                 // noise
                layer[3][i] = (fu < 0.5f ? fu : 1.0f - fu) * 40.0f + ValueNoise(c, r, 14.0f, seed, 7);  // ridge
            }
        }
        for (int k = 0; k < 4; ++k) layers[k] = layer[k].data();
        inputs.grid = &grid.desc;
        inputs.primaryClass = prim.data();
        inputs.secondaryClass = sec.data();
        inputs.scalarLayers = layers;
        inputs.outsideScalars = outside;
        inputs.scalarCount = 4;
        params.texelsPerUnit = t;
        params.seed = seed;
    }
};

struct Golden { const SizeDef* size; uint32_t seed; uint64_t hash; double landFrac; uint64_t noOwner; double meanMargin; };

// x64 MSVC only. Regenerate with CFB_PRINT_GOLDENS=1 (see header comment).
inline const Golden kGoldens[] = {
    { &kSmall, 1, 0xDFB5ECF27BDE896Dull, 0.67909, 25426, 246.0431 }, { &kSmall, 2, 0x8F9B3CA0B35B4BC5ull, 0.77737, 26698, 243.1408 }, { &kSmall, 3, 0xBF49A976DDDDA4F8ull, 0.70280, 25235, 244.3278 },
    { &kStandard, 1, 0x51087911B13DC411ull, 0.73929, 32226, 244.0712 }, { &kStandard, 2, 0x44D56581B0B81C14ull, 0.74115, 33541, 244.6256 }, { &kStandard, 3, 0x417DF077E994F4F4ull, 0.72340, 32571, 244.4023 },
    { &kLarge, 1, 0x8E566E366AB96F43ull, 0.74044, 41357, 243.8088 }, { &kLarge, 2, 0xC33965758B9FFD46ull, 0.68755, 42245, 244.9792 }, { &kLarge, 3, 0x45BC5181DB056902ull, 0.70652, 41363, 244.4738 },
};

inline bool PrintMode() { const char* v = std::getenv("CFB_PRINT_GOLDENS"); return v && v[0] == '1'; }
}
