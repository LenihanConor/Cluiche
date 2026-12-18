// TestCellFieldBakeSeam.cpp - AC 13: a square-grid ITexelOwner bakes with no hex code in the path

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/SquareTestOwner.h>

#include <cmath>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::SquareTestGrid;
using Dia::CellFieldBake::Testing::SquareTestOwner;

TEST(CellFieldBakeSeam, SquareGridBakesWithTwoSecondaryClasses)
{
    constexpr uint32_t W = 10, H = 8;
    SquareTestGrid grid(W, H);
    SquareTestOwner owner(W, H);
    std::vector<uint8_t> prim(W * H, 0), sec(W * H, 0);
    for (uint32_t r = 0; r < H; ++r)
        for (uint32_t c = 0; c < W; ++c)
            sec[r * W + c] = (c < W / 2) ? 0 : 1;
    std::vector<float> layer(W * H, 2.0f);
    const float* layers[1] = { layer.data() };

    BakeInputs in;
    in.grid = &grid.desc;
    in.primaryClass = prim.data();
    in.secondaryClass = sec.data();
    in.scalarLayers = layers;
    in.scalarCount = 1;
    BakeParams p;
    p.texelsPerUnit = 32.0f;   // fine enough that texels beside the border have margin is small at sigma2 0.7 (the diamond ring kernel is truncated across the border, so not < 40)
    p.warpAmplitude = 0.0f;

    BakedFields f;
    ASSERT_TRUE(Bake(in, owner, p, f));
    EXPECT_EQ(f.rect.w, static_cast<uint32_t>(std::ceil(W * p.texelsPerUnit)));
    EXPECT_EQ(f.rect.h, static_cast<uint32_t>(std::ceil(H * p.texelsPerUnit)));

    const float border = W / 2.0f;
    for (uint32_t j = 0; j < f.rect.h; ++j)
    {
        for (uint32_t i = 0; i < f.rect.w; ++i)
        {
            const size_t idx = static_cast<size_t>(j) * f.rect.w + i;
            const float x = (static_cast<float>(i) + 0.5f) / p.texelsPerUnit;
            const float y = (static_cast<float>(j) + 0.5f) / p.texelsPerUnit;
            ASSERT_NE(f.owner[idx], kNoOwner);
            ASSERT_LT(f.owner[idx], W * H);
            EXPECT_EQ(f.owner[idx], owner.OwnerOf(x, y));
            const float d = std::fabs(x - border);
            if (d > 1.5f)
            {
                EXPECT_EQ(f.secondary[idx], x < border ? 0 : 1) << i << "," << j;
                EXPECT_EQ(f.margin[idx], 255) << i << "," << j;
            }
            if (d < 0.05f && y > 1.5f && y < H - 1.5f)
                EXPECT_LT(f.margin[idx], 80) << i << "," << j;
        }
    }

    uint16_t o = 0;
    ASSERT_TRUE(OwnerAt(f, p, 2.5f, 3.5f, o));
    EXPECT_EQ(o, 3 * W + 2);
    ASSERT_TRUE(OwnerAt(f, p, 7.5f, 1.5f, o));
    EXPECT_EQ(o, 1 * W + 7);
    EXPECT_FALSE(OwnerAt(f, p, -1.0f, 1.0f, o));
}
