// TestCellFieldBakeQuery.cpp - Tests for OwnerAt / SampleAt

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>

#include <cmath>
#include <limits>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    constexpr uint32_t kW = 8;
    constexpr uint32_t kH = 6;
    constexpr float kT = 4.0f;

    struct QFixture
    {
        HexTestGrid grid{ kW, kH };
        HexFlatTopOddQOwner owner{ kW, kH };
        std::vector<uint8_t> prim, sec;
        std::vector<float> layerA, layerB;
        const float* layers[2];
        float outside[2] = { 7.0f, -3.0f };
        BakeInputs inputs;
        BakeParams params;

        QFixture()
        {
            const size_t n = static_cast<size_t>(kW) * kH;
            prim.resize(n); sec.resize(n); layerA.resize(n); layerB.resize(n);
            for (size_t i = 0; i < n; ++i)
            {
                prim[i] = static_cast<uint8_t>(i % 3);
                sec[i] = static_cast<uint8_t>(i % 5);
                layerA[i] = 0.25f * static_cast<float>(i % 7);
                layerB[i] = 1.5f + static_cast<float>(i % 3);
            }
            layers[0] = layerA.data();
            layers[1] = layerB.data();
            inputs.grid = &grid.desc;
            inputs.primaryClass = prim.data();
            inputs.secondaryClass = sec.data();
            inputs.scalarLayers = layers;
            inputs.outsideScalars = outside;
            inputs.scalarCount = 2;
            params.texelsPerUnit = kT;
        }
    };

    float StoredScalar(const BakedFields& f, uint32_t gi, uint32_t gj, uint32_t s)
    {
        const size_t idx = static_cast<size_t>(gj - f.rect.y) * f.rect.w + (gi - f.rect.x);
        return HalfToFloat(f.scalars[idx * f.scalarCount + s]);
    }

    uint16_t StoredOwner(const BakedFields& f, uint32_t gi, uint32_t gj)
    {
        return f.owner[static_cast<size_t>(gj - f.rect.y) * f.rect.w + (gi - f.rect.x)];
    }
}

TEST(CellFieldBakeQuery, OwnerAtMatchesStoredWholeBake)
{
    QFixture fx;
    BakedFields f;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, f));
    const float step = 0.01f / kT;
    for (uint32_t j = 0; j < f.rect.h; j += 3)
    {
        for (uint32_t i = 0; i < f.rect.w; i += 2)
        {
            const float px[3] = { (i + 0.5f) / kT, (i + step * 0.0f + 0.02f) / kT, (i + 0.98f) / kT };
            const float py[3] = { (j + 0.5f) / kT, (j + 0.02f) / kT, (j + 0.98f) / kT };
            for (int a = 0; a < 3; ++a)
            {
                for (int b = 0; b < 3; ++b)
                {
                    uint16_t o = 0;
                    ASSERT_TRUE(OwnerAt(f, fx.params, px[a], py[b], o));
                    EXPECT_EQ(o, StoredOwner(f, i, j));
                }
            }
        }
    }
}

TEST(CellFieldBakeQuery, OwnerAtMatchesStoredOffsetTile)
{
    QFixture fx;
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(fx.owner, fx.params, tg));
    TexelRect r{ 5, 7, 11, 9 };
    BakedFields f;
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, r, f));
    for (uint32_t j = r.y; j < r.y + r.h; ++j)
    {
        for (uint32_t i = r.x; i < r.x + r.w; ++i)
        {
            const float xs[3] = { (i + 0.5f) / kT, (i + 0.02f) / kT, (i + 0.98f) / kT };
            const float ys[3] = { (j + 0.5f) / kT, (j + 0.02f) / kT, (j + 0.98f) / kT };
            for (int a = 0; a < 3; ++a)
            {
                uint16_t o = 0;
                ASSERT_TRUE(OwnerAt(f, fx.params, xs[a], ys[a], o));
                EXPECT_EQ(o, StoredOwner(f, i, j));
            }
        }
    }
}

TEST(CellFieldBakeQuery, OwnerAtFalseOutsideRect)
{
    QFixture fx;
    TexelRect r{ 5, 7, 11, 9 };
    BakedFields f;
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, r, f));
    uint16_t o = 123;
    const float x0 = r.x / kT, x1 = (r.x + r.w) / kT;
    const float y0 = r.y / kT, y1 = (r.y + r.h) / kT;
    const float xm = (x0 + x1) * 0.5f, ym = (y0 + y1) * 0.5f;
    EXPECT_TRUE(OwnerAt(f, fx.params, xm, ym, o));
    EXPECT_FALSE(OwnerAt(f, fx.params, x0 - 0.01f, ym, o));
    EXPECT_FALSE(OwnerAt(f, fx.params, x1 + 0.01f, ym, o));
    EXPECT_FALSE(OwnerAt(f, fx.params, xm, y0 - 0.01f, o));
    EXPECT_FALSE(OwnerAt(f, fx.params, xm, y1 + 0.01f, o));
    EXPECT_FALSE(OwnerAt(f, fx.params, x1, ym, o));    // exactly far edge
    EXPECT_FALSE(OwnerAt(f, fx.params, xm, y1, o));
    EXPECT_TRUE(OwnerAt(f, fx.params, x0, y0, o));     // near edge inclusive
    const float nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(OwnerAt(f, fx.params, nan, ym, o));
    EXPECT_FALSE(OwnerAt(f, fx.params, xm, nan, o));
    EXPECT_FALSE(OwnerAt(f, fx.params, -1.0f, -1.0f, o));
}

TEST(CellFieldBakeQuery, OwnerAtEmptyFieldsFalse)
{
    QFixture fx;
    BakedFields f;
    uint16_t o = 0;
    EXPECT_FALSE(OwnerAt(f, fx.params, 0.0f, 0.0f, o));
}

TEST(CellFieldBakeQuery, OwnerAtNoOwnerOutsideGridInsideRect)
{
    QFixture fx;
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(fx.owner, fx.params, tg));
    BakedFields f;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, f));
    bool found = false;
    for (uint32_t j = 0; j < f.rect.h && !found; ++j)
    {
        for (uint32_t i = 0; i < f.rect.w; ++i)
        {
            if (StoredOwner(f, i, j) == kNoOwner)
            {
                uint16_t o = 0;
                ASSERT_TRUE(OwnerAt(f, fx.params, (i + 0.5f) / kT, (j + 0.5f) / kT, o));
                EXPECT_EQ(o, kNoOwner);
                found = true;
                break;
            }
        }
    }
    EXPECT_TRUE(found);
}

TEST(CellFieldBakeQuery, SampleAtTexelCentreEqualsStored)
{
    QFixture fx;
    BakedFields f;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, f));
    for (uint32_t s = 0; s < 2; ++s)
    {
        for (uint32_t j = 0; j < f.rect.h; ++j)
        {
            for (uint32_t i = 0; i < f.rect.w; ++i)
            {
                float v = 0;
                ASSERT_TRUE(SampleAt(f, fx.params, s, (i + 0.5f) / kT, (j + 0.5f) / kT, v));
                EXPECT_NEAR(v, StoredScalar(f, i, j, s), 1e-6f);
            }
        }
    }
}

TEST(CellFieldBakeQuery, SampleAtTexelCornerIsMeanOfFour)
{
    QFixture fx;
    BakedFields f;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, f));
    for (uint32_t j = 1; j < f.rect.h; j += 2)
    {
        for (uint32_t i = 1; i < f.rect.w; i += 2)
        {
            // corner shared by texels (i-1,j-1),(i,j-1),(i-1,j),(i,j)
            const float mean = 0.25f * (StoredScalar(f, i - 1, j - 1, 0) + StoredScalar(f, i, j - 1, 0)
                                      + StoredScalar(f, i - 1, j, 0) + StoredScalar(f, i, j, 0));
            float v = 0;
            ASSERT_TRUE(SampleAt(f, fx.params, 0, static_cast<float>(i) / kT, static_cast<float>(j) / kT, v));
            EXPECT_NEAR(v, mean, 1e-5f);
        }
    }
}

TEST(CellFieldBakeQuery, SampleAtLinearBetweenCentres)
{
    QFixture fx;
    BakedFields f;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, f));
    const uint32_t i = 6, j = 9;
    const float a = StoredScalar(f, i, j, 0), b = StoredScalar(f, i + 1, j, 0);
    for (float t : { 0.0f, 0.25f, 0.5f, 0.8f, 1.0f })
    {
        float v = 0;
        ASSERT_TRUE(SampleAt(f, fx.params, 0, (i + 0.5f + t) / kT, (j + 0.5f) / kT, v));
        EXPECT_NEAR(v, a + (b - a) * t, 1e-5f);
    }
    const float c = StoredScalar(f, i, j + 1, 0);
    float v = 0;
    ASSERT_TRUE(SampleAt(f, fx.params, 0, (i + 0.5f) / kT, (j + 1.0f) / kT, v));
    EXPECT_NEAR(v, 0.5f * (a + c), 1e-5f);
}

TEST(CellFieldBakeQuery, SampleAtClampedAtRectEdges)
{
    QFixture fx;
    TexelRect r{ 5, 7, 11, 9 };
    BakedFields f;
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, r, f));
    float v = 0;
    // within half a texel of the low corner
    ASSERT_TRUE(SampleAt(f, fx.params, 0, (r.x + 0.1f) / kT, (r.y + 0.1f) / kT, v));
    EXPECT_NEAR(v, StoredScalar(f, r.x, r.y, 0), 1e-6f);
    // within half a texel of the high corner
    ASSERT_TRUE(SampleAt(f, fx.params, 0, (r.x + r.w - 0.1f) / kT, (r.y + r.h - 0.1f) / kT, v));
    EXPECT_NEAR(v, StoredScalar(f, r.x + r.w - 1, r.y + r.h - 1, 0), 1e-6f);
}

TEST(CellFieldBakeQuery, SampleAtFalseCases)
{
    QFixture fx;
    TexelRect r{ 5, 7, 11, 9 };
    BakedFields f;
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, r, f));
    const float xm = (r.x + r.w * 0.5f) / kT, ym = (r.y + r.h * 0.5f) / kT;
    float v = 0;
    EXPECT_TRUE(SampleAt(f, fx.params, 1, xm, ym, v));
    EXPECT_FALSE(SampleAt(f, fx.params, 2, xm, ym, v));
    EXPECT_FALSE(SampleAt(f, fx.params, 0, (r.x - 0.1f) / kT, ym, v));
    EXPECT_FALSE(SampleAt(f, fx.params, 0, (r.x + r.w) / kT, ym, v));
    EXPECT_FALSE(SampleAt(f, fx.params, 0, xm, (r.y + r.h + 0.1f) / kT, v));
    EXPECT_FALSE(SampleAt(f, fx.params, 0, std::numeric_limits<float>::quiet_NaN(), ym, v));
    BakedFields empty;
    EXPECT_FALSE(SampleAt(empty, fx.params, 0, 0.0f, 0.0f, v));
}

TEST(CellFieldBakeQuery, TileMatchesWholeBakeInsideByOneTexel)
{
    QFixture fx;
    BakedFields whole, tile;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, whole));
    TexelRect r{ 5, 7, 11, 9 };
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, r, tile));
    for (float y = (r.y + 1.0f) / kT; y < (r.y + r.h - 1.0f) / kT; y += 0.13f)
    {
        for (float x = (r.x + 1.0f) / kT; x < (r.x + r.w - 1.0f) / kT; x += 0.11f)
        {
            float a = 0, b = 0;
            uint16_t oa = 0, ob = 1;
            ASSERT_TRUE(SampleAt(whole, fx.params, 0, x, y, a));
            ASSERT_TRUE(SampleAt(tile, fx.params, 0, x, y, b));
            EXPECT_EQ(a, b);
            ASSERT_TRUE(OwnerAt(whole, fx.params, x, y, oa));
            ASSERT_TRUE(OwnerAt(tile, fx.params, x, y, ob));
            EXPECT_EQ(oa, ob);
        }
    }
}
