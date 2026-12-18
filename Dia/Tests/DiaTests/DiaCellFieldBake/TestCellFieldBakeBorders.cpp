// TestCellFieldBakeBorders.cpp - AC 9: class borders ignore the hex outline

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    constexpr uint32_t kW = 16;
    constexpr uint32_t kH = 12;

    // Distance from (x, y) to the nearest edge of its nearest-centre flat-top hex (edge length 1).
    float DistToHexEdge(const HexFlatTopOddQOwner& owner, float x, float y)
    {
        const uint16_t cell = owner.OwnerOf(x, y);
        float cx, cy;
        owner.CellCentre(cell, cx, cy);
        const float dx = x - cx, dy = y - cy;
        const float s = 0.8660254037844386f, h = 0.5f;
        const float normals[3][2] = { { 0.0f, 1.0f }, { s, h }, { s, -h } };
        float best = 1e9f;
        for (const auto& n : normals)
            best = std::min(best, s - std::fabs(dx * n[0] + dy * n[1]));
        return best;
    }

    // Fraction of interior border texels (margin < 40) whose distance to the nearest hex edge satisfies pred
    template <typename Pred>
    double BorderFraction(float warp, float sigma2, float texelsPerUnit, size_t& borderCount, Pred pred)
    {
        HexTestGrid grid(kW, kH);
        HexFlatTopOddQOwner owner(kW, kH);
        std::vector<uint8_t> prim(kW * kH, 0), sec(kW * kH, 0);
        for (uint32_t r = 0; r < kH; ++r)
            for (uint32_t c = 0; c < kW; ++c)
                sec[r * kW + c] = (c < kW / 2) ? 0 : 1;
        std::vector<float> layer(kW * kH, 0.0f);
        const float* layers[1] = { layer.data() };
        BakeInputs in;
        in.grid = &grid.desc;
        in.primaryClass = prim.data();
        in.secondaryClass = sec.data();
        in.scalarLayers = layers;
        in.scalarCount = 1;
        BakeParams p;
        p.texelsPerUnit = texelsPerUnit;
        p.warpAmplitude = warp;
        p.sigma2 = sigma2;
        p.seed = 1234;
        BakedFields f;
        EXPECT_TRUE(Bake(in, owner, p, f));

        float ex, ey;
        owner.Bounds(ex, ey);
        borderCount = 0;
        size_t hits = 0;
        for (uint32_t j = 0; j < f.rect.h; ++j)
        {
            for (uint32_t i = 0; i < f.rect.w; ++i)
            {
                const size_t idx = static_cast<size_t>(j) * f.rect.w + i;
                if (f.margin[idx] >= 40) continue;
                const float x = (static_cast<float>(i) + 0.5f) / p.texelsPerUnit;
                const float y = (static_cast<float>(j) + 0.5f) / p.texelsPerUnit;
                if (x < 4.5f || y < 3.0f || x > ex - 4.5f || y > ey - 3.0f) continue;   // 3 cells from grid edge
                ++borderCount;
                if (pred(DistToHexEdge(owner, x, y))) ++hits;
            }
        }
        return borderCount ? static_cast<double>(hits) / static_cast<double>(borderCount) : 0.0;
    }
}

TEST(SLOW_CellFieldBakeBorders, WarpedBordersLeaveHexEdges)
{
    size_t n = 0;
    const double frac = BorderFraction(0.5f, 0.7f, 10.0f, n, [](float d) { return d > 0.1f; });
    std::printf("AC9 warped: border=%zu fractionFar=%f\n", n, frac);
    ASSERT_GT(n, 50u);
    EXPECT_GE(frac, 0.30);
}

TEST(SLOW_CellFieldBakeBorders, UnwarpedSharpBordersFollowHexEdges)
{
    size_t n = 0;
    const double frac = BorderFraction(0.0f, 0.01f, 60.0f, n, [](float d) { return d <= 0.05f; });
    std::printf("AC9 unwarped: border=%zu fractionNear=%f\n", n, frac);
    ASSERT_GT(n, 20u);
    EXPECT_GE(frac, 0.95);
}
