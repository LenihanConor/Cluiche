// TestCellFieldBakeOwner.cpp - Tests for ITexelOwner and HexFlatTopOddQOwner

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <cmath>

using namespace Dia::CellFieldBake;

namespace
{
    constexpr float kSq3 = 1.7320508075688772f;

    struct Size { uint32_t w, h; };
    const Size kSizes[] = { {7, 6}, {6, 7}, {1, 1}, {2, 2}, {5, 5}, {8, 3}, {3, 8} };
}

TEST(CellFieldBakeOwner, OwnerOfEveryCentreIsThatCell)
{
    for (const Size& s : kSizes)
    {
        HexFlatTopOddQOwner owner(s.w, s.h);
        for (uint32_t c = 0; c < s.w * s.h; ++c)
        {
            float x = 0.0f, y = 0.0f;
            owner.CellCentre(static_cast<uint16_t>(c), x, y);
            EXPECT_EQ(owner.OwnerOf(x, y), c) << s.w << "x" << s.h << " cell " << c;
        }
    }
}

TEST(CellFieldBakeOwner, PointsNearCentreMapToThatCell)
{
    // Inscribed radius of a unit-edge hex is sqrt(3)/2 = 0.866; offsets under 0.8 in every direction stay inside.
    const float offsets[][2] = { {0.5f, 0.0f}, {-0.5f, 0.0f}, {0.0f, 0.7f}, {0.0f, -0.7f},
                                 {0.3f, 0.3f}, {-0.3f, 0.3f}, {0.3f, -0.3f}, {-0.3f, -0.3f}, {0.79f, 0.0f}, {0.0f, 0.79f} };
    for (const Size& s : kSizes)
    {
        HexFlatTopOddQOwner owner(s.w, s.h);
        for (uint32_t c = 0; c < s.w * s.h; ++c)
        {
            float cx = 0.0f, cy = 0.0f;
            owner.CellCentre(static_cast<uint16_t>(c), cx, cy);
            for (const auto& o : offsets)
            {
                const float px = cx + o[0], py = cy + o[1];
                // Offsets that leave the bounds legitimately belong to no cell, skip those
                float ex = 0.0f, ey = 0.0f;
                owner.Bounds(ex, ey);
                if (px < 0.0f || py < 0.0f || px > ex || py > ey) continue;
                EXPECT_EQ(owner.OwnerOf(px, py), c) << s.w << "x" << s.h << " cell " << c << " off " << o[0] << "," << o[1];
            }
        }
    }
}

TEST(CellFieldBakeOwner, OutsideGridIsNoOwner)
{
    HexFlatTopOddQOwner owner(7, 6);
    float ex = 0.0f, ey = 0.0f;
    owner.Bounds(ex, ey);

    EXPECT_EQ(owner.OwnerOf(-0.1f, 2.0f), kNoOwner);
    EXPECT_EQ(owner.OwnerOf(2.0f, -0.1f), kNoOwner);
    EXPECT_EQ(owner.OwnerOf(-5.0f, -5.0f), kNoOwner);
    EXPECT_EQ(owner.OwnerOf(ex + 0.1f, 2.0f), kNoOwner);
    EXPECT_EQ(owner.OwnerOf(2.0f, ey + 0.1f), kNoOwner);
    EXPECT_EQ(owner.OwnerOf(1000.0f, 1000.0f), kNoOwner);
    EXPECT_EQ(owner.OwnerOf(-1000.0f, 3.0f), kNoOwner);
    // Origin corner lies outside the first hex
    EXPECT_EQ(owner.OwnerOf(0.0f, 0.0f), kNoOwner);
}

TEST(CellFieldBakeOwner, BoundsFormula)
{
    HexFlatTopOddQOwner owner(7, 6);
    float ex = 0.0f, ey = 0.0f;
    owner.Bounds(ex, ey);
    EXPECT_NEAR(ex, 6 * 1.5f + 2.0f, 1e-5f);
    EXPECT_NEAR(ey, 6 * kSq3 + kSq3 / 2.0f, 1e-4f);
}

TEST(CellFieldBakeOwner, CentresInsideBounds)
{
    for (const Size& s : kSizes)
    {
        HexFlatTopOddQOwner owner(s.w, s.h);
        float ex = 0.0f, ey = 0.0f;
        owner.Bounds(ex, ey);
        for (uint32_t c = 0; c < s.w * s.h; ++c)
        {
            float x = 0.0f, y = 0.0f;
            owner.CellCentre(static_cast<uint16_t>(c), x, y);
            // Whole hex (radius 1 horizontally, sqrt(3)/2 vertically) lies inside the bounds
            EXPECT_GE(x - 1.0f, -1e-5f);
            EXPECT_LE(x + 1.0f, ex + 1e-5f);
            EXPECT_GE(y - kSq3 / 2.0f, -1e-5f);
            EXPECT_LE(y + kSq3 / 2.0f, ey + 1e-5f);
        }
    }
}

TEST(CellFieldBakeOwner, CentresAreDistinct)
{
    HexFlatTopOddQOwner owner(7, 6);
    const uint32_t n = 42;
    for (uint32_t a = 0; a < n; ++a)
    {
        float ax = 0.0f, ay = 0.0f;
        owner.CellCentre(static_cast<uint16_t>(a), ax, ay);
        for (uint32_t b = a + 1; b < n; ++b)
        {
            float bx = 0.0f, by = 0.0f;
            owner.CellCentre(static_cast<uint16_t>(b), bx, by);
            EXPECT_GT(std::hypot(ax - bx, ay - by), 1.0f) << a << " vs " << b;
        }
    }
}

TEST(CellFieldBakeOwner, NeighbourCentresAreSqrt3Apart)
{
    const uint32_t w = 7, h = 6;
    HexFlatTopOddQOwner owner(w, h);
    // Neighbour offsets from the prototype: even column, then odd column (NE, N, NW, SW, S, SE)
    const int offs[2][6][2] = {
        { {+1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {0, +1}, {+1, 0} },
        { {+1, 0}, {0, -1}, {-1, 0}, {-1, +1}, {0, +1}, {+1, +1} } };
    uint32_t checked = 0;
    for (uint32_t row = 0; row < h; ++row)
    {
        for (uint32_t col = 0; col < w; ++col)
        {
            float x = 0.0f, y = 0.0f;
            owner.CellCentre(static_cast<uint16_t>(row * w + col), x, y);
            for (const auto& o : offs[col & 1])
            {
                const int nc = static_cast<int>(col) + o[0], nr = static_cast<int>(row) + o[1];
                if (nc < 0 || nr < 0 || nc >= static_cast<int>(w) || nr >= static_cast<int>(h)) continue;
                float nx = 0.0f, ny = 0.0f;
                owner.CellCentre(static_cast<uint16_t>(nr * w + nc), nx, ny);
                EXPECT_NEAR(std::hypot(x - nx, y - ny), kSq3, 1e-4f);
                ++checked;
            }
        }
    }
    EXPECT_GT(checked, 100u);
}

TEST(CellFieldBakeOwner, UsableThroughInterface)
{
    HexFlatTopOddQOwner hex(4, 4);
    const ITexelOwner& owner = hex;
    float x = 0.0f, y = 0.0f;
    owner.CellCentre(5, x, y);
    EXPECT_EQ(owner.OwnerOf(x, y), 5u);
}
