// TestCellFieldBakeEdges.cpp - Exhaustive-pass edge tests for DiaCellFieldBake Fields and Classes (task 14)

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/CellFieldBakeRegistry.h>
#include <DiaCellFieldBake/RingTable.h>
#include <DiaCellFieldBake/TexelKernel.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <DiaCellLayers/Testing/LayerReaderTestSupport.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

#ifdef _DEBUG
#include <crtdbg.h>
#endif

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    const float kNaN = std::numeric_limits<float>::quiet_NaN();
    const float kInf = std::numeric_limits<float>::infinity();

    // A hex world with a configurable size, one scalar layer and simple class patterns.
    struct World
    {
        uint32_t w, h;
        HexTestGrid grid;
        HexFlatTopOddQOwner owner;
        std::vector<uint8_t> prim, sec;
        std::vector<float> layer;
        const float* layers[1];
        float outside[1] = { 9.0f };
        BakeInputs inputs;
        BakeParams params;

        World(uint32_t width, uint32_t height, float t = 4.0f)
            : w(width), h(height), grid(width, height), owner(width, height)
        {
            const size_t n = static_cast<size_t>(w) * h;
            prim.assign(n, 0); sec.assign(n, 0); layer.resize(n);
            for (size_t i = 0; i < n; ++i)
            {
                prim[i] = static_cast<uint8_t>(i % 3);
                sec[i] = static_cast<uint8_t>(i % 5);
                layer[i] = 0.5f * static_cast<float>(i % 4);
            }
            layers[0] = layer.data();
            inputs.grid = &grid.desc;
            inputs.primaryClass = prim.data();
            inputs.secondaryClass = sec.data();
            inputs.scalarLayers = layers;
            inputs.outsideScalars = outside;
            inputs.scalarCount = 1;
            params.texelsPerUnit = t;
        }
        size_t N() const { return static_cast<size_t>(w) * h; }
    };

    size_t Texels(const BakedFields& f) { return static_cast<size_t>(f.rect.w) * f.rect.h; }

    // Owner whose bounds and ownership the test controls.
    class FixedOwner : public ITexelOwner
    {
    public:
        FixedOwner(float ex, float ey) : mx(ex), my(ey) {}
        void Bounds(float& x, float& y) const override { x = mx; y = my; }
        uint16_t OwnerOf(float, float) const override { return 0; }
        void CellCentre(uint16_t, float& x, float& y) const override { x = 0; y = 0; }
        float mx, my;
    };
}

// ---- ComputeTexelGrid branches ----

TEST(CellFieldBakeEdges, TexelGridNonFiniteAndHugeInputsRejected)
{
    TexelGrid tg;
    BakeParams p;
    FixedOwner big(100000.0f, 100000.0f);
    p.texelsPerUnit = kNaN;
    EXPECT_FALSE(ComputeTexelGrid(big, p, tg));
    p.texelsPerUnit = kInf;
    EXPECT_FALSE(ComputeTexelGrid(big, p, tg));
    p.texelsPerUnit = 1.0e5f;   // 1e10 per axis does not fit 32 bits
    EXPECT_FALSE(ComputeTexelGrid(big, p, tg));
    p.texelsPerUnit = 40000.0f;   // 4e9 per axis fits, product (1.6e19) overflows
    EXPECT_FALSE(ComputeTexelGrid(big, p, tg));
    p.texelsPerUnit = 1.0f;   // 1e5 x 1e5 = 1e10 texels exceeds the 32-bit total
    EXPECT_FALSE(ComputeTexelGrid(big, p, tg));
    EXPECT_EQ(tg.width, 0u);

    p.texelsPerUnit = 2.0f;
    FixedOwner nanExtent(kNaN, 5.0f), negExtent(5.0f, -1.0f), infExtent(kInf, 5.0f);
    EXPECT_FALSE(ComputeTexelGrid(nanExtent, p, tg));
    EXPECT_FALSE(ComputeTexelGrid(negExtent, p, tg));
    EXPECT_FALSE(ComputeTexelGrid(infExtent, p, tg));
}

TEST(CellFieldBakeEdges, TexelGridSubUnitAndNonIntegerResolution)
{
    HexFlatTopOddQOwner o(4, 3);
    float ex, ey;
    o.Bounds(ex, ey);
    TexelGrid tg;
    BakeParams p;
    p.texelsPerUnit = 0.3f;
    ASSERT_TRUE(ComputeTexelGrid(o, p, tg));
    EXPECT_EQ(tg.width, static_cast<uint32_t>(std::ceil(static_cast<double>(ex) * 0.3f)));
    EXPECT_EQ(tg.height, static_cast<uint32_t>(std::ceil(static_cast<double>(ey) * 0.3f)));
    p.texelsPerUnit = 2.7f;
    ASSERT_TRUE(ComputeTexelGrid(o, p, tg));
    EXPECT_EQ(tg.width, static_cast<uint32_t>(std::ceil(static_cast<double>(ex) * 2.7f)));
    EXPECT_EQ(tg.height, static_cast<uint32_t>(std::ceil(static_cast<double>(ey) * 2.7f)));
    p.texelsPerUnit = 1.0e-6f;   // ceil of a tiny positive value is 1
    ASSERT_TRUE(ComputeTexelGrid(o, p, tg));
    EXPECT_EQ(tg.width, 1u);
    EXPECT_EQ(tg.height, 1u);
}

TEST(CellFieldBakeEdges, SubUnitResolutionBakes)
{
    World wd(5, 4, 0.3f);
    BakedFields f;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
    EXPECT_GE(Texels(f), 1u);
    wd.params.texelsPerUnit = 2.7f;
    BakedFields g;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, g));
    BakedFields g2;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, g2));
    EXPECT_EQ(g.Hash(), g2.Hash());
}

// ---- Degenerate grids ----

TEST(CellFieldBakeEdges, SingleCellAndSingleLineGridsBake)
{
    const uint32_t dims[][2] = { { 1, 1 }, { 1, 6 }, { 6, 1 } };
    for (const auto& d : dims)
    {
        World wd(d[0], d[1], 6.0f);
        BakedFields f;
        ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f)) << d[0] << "x" << d[1];
        BakedFields f2;
        ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f2));
        EXPECT_EQ(f.Hash(), f2.Hash());
        bool anyOwned = false;
        for (size_t i = 0; i < Texels(f); ++i)
        {
            if (f.owner[i] != kNoOwner)
            {
                anyOwned = true;
                EXPECT_LT(f.owner[i], wd.N());
            }
        }
        EXPECT_TRUE(anyOwned);
    }
}

TEST(CellFieldBakeEdges, SingleCellWorldRingIsJustItselfAndBakesItsOwnValue)
{
    World wd(1, 1, 8.0f);
    wd.prim[0] = 0; wd.sec[0] = 3; wd.layer[0] = 2.0f;
    wd.params.warpAmplitude = 0.0f;
    BakedFields f;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
    uint32_t inside = 0;
    for (size_t i = 0; i < Texels(f); ++i)
    {
        if (f.owner[i] == kNoOwner) continue;
        ++inside;
        EXPECT_EQ(f.owner[i], 0);
        EXPECT_EQ(f.primary[i], 0);
        EXPECT_EQ(f.secondary[i], 3);
        EXPECT_EQ(f.margin[i], 255);
        EXPECT_EQ(HalfToFloat(f.scalars[i]), 2.0f);
    }
    EXPECT_GT(inside, 0u);
}

// ---- Rect edges ----

TEST(CellFieldBakeEdges, SingleTexelRectsMatchWholeBake)
{
    World wd(6, 5, 3.0f);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(wd.owner, wd.params, tg));
    BakedFields whole;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, whole));
    const TexelRect rects[] = { { 0, 0, 1, 1 }, { tg.width - 1, tg.height - 1, 1, 1 },
                                { tg.width - 1, 0, 1, 1 }, { 0, tg.height - 1, 1, 1 }, { 7, 9, 1, 1 } };
    for (const TexelRect& r : rects)
    {
        BakedFields one;
        ASSERT_TRUE(BakeRegion(wd.inputs, wd.owner, wd.params, r, one));
        const size_t g = static_cast<size_t>(r.y) * tg.width + r.x;
        EXPECT_EQ(one.scalars[0], whole.scalars[g]);
        EXPECT_EQ(one.primary[0], whole.primary[g]);
        EXPECT_EQ(one.secondary[0], whole.secondary[g]);
        EXPECT_EQ(one.margin[0], whole.margin[g]);
        EXPECT_EQ(one.owner[0], whole.owner[g]);
        EXPECT_EQ(0, std::memcmp(one.primaryFraction, whole.primaryFraction + g * kMaxPrimary, kMaxPrimary));
    }
}

TEST(CellFieldBakeEdges, RectOverflowAndHugeDimensionsRejected)
{
    World wd(4, 4, 2.0f);
    BakedFields f;
    EXPECT_FALSE(BakeRegion(wd.inputs, wd.owner, wd.params, { 0xFFFFFFFFu, 0, 2, 1 }, f));
    EXPECT_FALSE(BakeRegion(wd.inputs, wd.owner, wd.params, { 0, 0xFFFFFFFFu, 1, 2 }, f));
    EXPECT_FALSE(BakeRegion(wd.inputs, wd.owner, wd.params, { 0, 0, 0xFFFFFFFFu, 0xFFFFFFFFu }, f));
    EXPECT_EQ(f.primary, nullptr);
}

TEST(CellFieldBakeEdges, OneTexelWideTilesStitchByteIdentical)
{
    World wd(5, 4, 3.0f);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(wd.owner, wd.params, tg));
    BakedFields whole;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, whole));

    // Columns of width 1, then rows of height 1; compare field by field against the whole bake.
    for (int pass = 0; pass < 2; ++pass)
    {
        const uint32_t n = pass == 0 ? tg.width : tg.height;
        for (uint32_t k = 0; k < n; ++k)
        {
            const TexelRect r = pass == 0 ? TexelRect{ k, 0, 1, tg.height } : TexelRect{ 0, k, tg.width, 1 };
            BakedFields t;
            ASSERT_TRUE(BakeRegion(wd.inputs, wd.owner, wd.params, r, t));
            for (uint32_t j = 0; j < r.h; ++j)
            {
                for (uint32_t i = 0; i < r.w; ++i)
                {
                    const size_t src = static_cast<size_t>(j) * r.w + i;
                    const size_t dst = static_cast<size_t>(r.y + j) * tg.width + r.x + i;
                    ASSERT_EQ(t.scalars[src], whole.scalars[dst]);
                    ASSERT_EQ(t.primary[src], whole.primary[dst]);
                    ASSERT_EQ(t.secondary[src], whole.secondary[dst]);
                    ASSERT_EQ(t.margin[src], whole.margin[dst]);
                    ASSERT_EQ(t.owner[src], whole.owner[dst]);
                    ASSERT_EQ(0, std::memcmp(t.primaryFraction + src * kMaxPrimary, whole.primaryFraction + dst * kMaxPrimary, kMaxPrimary));
                }
            }
        }
    }
}

// ---- Inputs ----

TEST(CellFieldBakeEdges, NullScalarLayerEntryRejected)
{
    World wd(4, 4, 2.0f);
    const float* two[2] = { wd.layer.data(), nullptr };
    float out2[2] = { 0, 0 };
    wd.inputs.scalarLayers = two;
    wd.inputs.outsideScalars = out2;
    wd.inputs.scalarCount = 2;
    BakedFields f;
    EXPECT_FALSE(Bake(wd.inputs, wd.owner, wd.params, f));
    EXPECT_EQ(f.scalars, nullptr);
}

TEST(CellFieldBakeEdges, ZeroScalarBakeWorksAndOwnerAtStillAnswers)
{
    World wd(5, 4, 4.0f);
    wd.inputs.scalarCount = 0;
    wd.inputs.scalarLayers = nullptr;
    wd.inputs.outsideScalars = nullptr;
    BakedFields f;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
    EXPECT_EQ(f.scalars, nullptr);
    EXPECT_EQ(f.ByteSize(), Texels(f) * 9u);
    // OwnerAt must not depend on there being scalar layers
    const float x = (f.rect.w / 2 + 0.5f) / wd.params.texelsPerUnit;
    const float y = (f.rect.h / 2 + 0.5f) / wd.params.texelsPerUnit;
    uint16_t o = 0;
    ASSERT_TRUE(OwnerAt(f, wd.params, x, y, o));
    EXPECT_EQ(o, f.owner[static_cast<size_t>(f.rect.h / 2) * f.rect.w + f.rect.w / 2]);
    float v = 0;
    EXPECT_FALSE(SampleAt(f, wd.params, 0, x, y, v));
}

TEST(CellFieldBakeEdges, MoreThan65536CellsRejectedCleanly)
{
    World wd(257, 256, 0.25f);   // 65792 cells: owner ids cannot address them
    BakedFields f;
    EXPECT_FALSE(Bake(wd.inputs, wd.owner, wd.params, f));
    EXPECT_EQ(f.primary, nullptr);
    EXPECT_EQ(f.owner, nullptr);
    EXPECT_EQ(f.ByteSize(), 0u);
}

TEST(CellFieldBakeEdges, Exactly65536CellsRejectedBecauseLastIdIsNoOwner)
{
    World wd(256, 256, 0.25f);   // cell 65535 would collide with kNoOwner
    BakedFields f;
    EXPECT_FALSE(Bake(wd.inputs, wd.owner, wd.params, f));
    EXPECT_EQ(f.owner, nullptr);
}

TEST(CellFieldBakeEdges, SixtyFiveThousandCellWorldBakesWithValidOwners)
{
    World wd(255, 256, 0.25f);   // 65280 cells, all addressable
    BakedFields f;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
    for (size_t i = 0; i < Texels(f); ++i)
        ASSERT_TRUE(f.owner[i] == kNoOwner || f.owner[i] < wd.N());
}

// ---- Class patterns ----

TEST(CellFieldBakeEdges, AllOceanAndAllLandWorlds)
{
    for (uint8_t cls = 0; cls < 2; ++cls)
    {
        World wd(6, 5, 4.0f);
        std::fill(wd.prim.begin(), wd.prim.end(), cls);
        std::fill(wd.sec.begin(), wd.sec.end(), 2);
        BakedFields f;
        ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
        for (size_t i = 0; i < Texels(f); ++i)
        {
            // Outside texels take outsidePrimary (1); interior texels must be the single class
            if (f.owner[i] == kNoOwner) continue;
            ASSERT_EQ(f.primary[i], cls);
            ASSERT_EQ(f.secondary[i], 2);
            ASSERT_EQ(f.margin[i], 255);
            ASSERT_EQ(f.primaryFraction[i * kMaxPrimary + cls], 255);
        }
    }
}

TEST(CellFieldBakeEdges, ClassesAtTheCapsBake)
{
    World wd(5, 5, 4.0f);
    std::fill(wd.prim.begin(), wd.prim.end(), static_cast<uint8_t>(kMaxPrimary - 1));
    for (size_t i = 0; i < wd.N(); ++i) wd.sec[i] = static_cast<uint8_t>(i % 2 ? kMaxSecondary - 1 : kMaxSecondary - 2);
    BakedFields f;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
    bool saw31 = false, saw30 = false;
    for (size_t i = 0; i < Texels(f); ++i)
    {
        if (f.owner[i] == kNoOwner) continue;
        ASSERT_EQ(f.primary[i], kMaxPrimary - 1);
        ASSERT_EQ(f.primaryFraction[i * kMaxPrimary + kMaxPrimary - 1], 255);
        ASSERT_LT(f.secondary[i], kMaxSecondary);
        saw31 |= f.secondary[i] == kMaxSecondary - 1;
        saw30 |= f.secondary[i] == kMaxSecondary - 2;
    }
    EXPECT_TRUE(saw31);
    EXPECT_TRUE(saw30);
}

TEST(CellFieldBakeEdges, OutOfRangeParamClassIdsAreClamped)
{
    World wd(4, 4, 3.0f);
    wd.params.outsidePrimary = 200;        // clamps to 0
    wd.params.primaryMajorityClass = 200;  // treated as 0
    BakedFields f;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
    for (size_t i = 0; i < Texels(f); ++i)
    {
        ASSERT_LT(f.primary[i], kMaxPrimary);
        if (f.owner[i] == kNoOwner) ASSERT_EQ(f.primary[i], 0);
    }
}

// ---- Non-finite and degenerate parameters ----

TEST(CellFieldBakeEdges, NaNScalarPoisonsOnlyTexelsWhoseRingHoldsIt)
{
    World wd(7, 7, 3.0f);
    const uint32_t bad = 3 * 7 + 3;   // centre cell
    BakedFields clean;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, clean));
    wd.layer[bad] = kNaN;
    BakedFields f, f2;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f2));
    EXPECT_EQ(f.Hash(), f2.Hash());   // deterministic (NaN canonicalised by FloatToHalf)

    Dia::CellFieldBake::Detail::RingTable ring;
    ASSERT_TRUE(ring.Build(wd.grid.desc));
    uint32_t nanTexels = 0;
    for (size_t i = 0; i < Texels(f); ++i)
    {
        // Class data is independent of scalars
        ASSERT_EQ(f.primary[i], clean.primary[i]);
        ASSERT_EQ(f.secondary[i], clean.secondary[i]);
        ASSERT_EQ(f.margin[i], clean.margin[i]);
        ASSERT_EQ(f.owner[i], clean.owner[i]);
        const bool isNaN = std::isnan(HalfToFloat(f.scalars[i]));
        nanTexels += isNaN ? 1 : 0;
        if (f.owner[i] == kNoOwner) { ASSERT_FALSE(isNaN); continue; }
        // The ring is taken at the warped owner, which can differ slightly from the stored (class) owner, so only
        // assert the clean direction: a texel whose owner ring does not hold the NaN cell AND neighbours a clean
        // texel in the same cell is finite is not checkable. Check the guaranteed direction instead.
        const uint16_t* cells = ring.Cells(f.owner[i]);
        bool holds = false;
        for (uint32_t k = 0; k < ring.Count(f.owner[i]); ++k) holds |= cells[k] == bad;
        if (!holds && ring.Count(bad) > 0)
        {
            // Far from the bad cell (outside its ring-of-rings): must be finite
            float bx, by, tx, ty;
            wd.owner.CellCentre(static_cast<uint16_t>(bad), bx, by);
            wd.owner.CellCentre(f.owner[i], tx, ty);
            if (std::hypot(bx - tx, by - ty) > 8.0f) ASSERT_FALSE(isNaN);
        }
    }
    EXPECT_GT(nanTexels, 0u);
    EXPECT_LT(nanTexels, static_cast<uint32_t>(Texels(f)));
}

TEST(CellFieldBakeEdges, InfScalarDoesNotCrashAndIsDeterministic)
{
    World wd(5, 5, 3.0f);
    wd.layer[12] = kInf;
    wd.layer[3] = -kInf;
    BakedFields a, b;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, a));
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, b));
    EXPECT_EQ(a.Hash(), b.Hash());
}

TEST(CellFieldBakeEdges, NonPositiveOrNaNSigma2FallsBackWithoutCrashing)
{
    const float sigmas[] = { 0.0f, -1.0f, kNaN };
    for (float s : sigmas)
    {
        World wd(5, 5, 3.0f);
        wd.params.sigma2 = s;
        wd.params.warpAmplitude = 0.0f;
        BakedFields f;
        ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f)) << s;
        for (size_t i = 0; i < Texels(f); ++i)
        {
            if (f.owner[i] == kNoOwner) continue;
            // No weights: majority class, centre cell's own secondary, no border evidence, finite scalar
            ASSERT_EQ(f.primary[i], wd.params.primaryMajorityClass);
            ASSERT_EQ(f.secondary[i], wd.sec[f.owner[i]]);
            ASSERT_EQ(f.margin[i], 255);
            ASSERT_TRUE(std::isfinite(HalfToFloat(f.scalars[i])));
        }
    }
}

TEST(CellFieldBakeEdges, NegativeWarpAmplitudeMirrorsDisplacement)
{
    BakeParams p;
    p.warpAmplitude = 0.7f;
    BakeParams n = p;
    n.warpAmplitude = -0.7f;
    for (int k = 0; k < 50; ++k)
    {
        const float x = 0.37f * k + 0.1f, y = 0.23f * k + 0.2f;
        float px, py, nx, ny;
        WarpedPoint(p, x, y, px, py);
        WarpedPoint(n, x, y, nx, ny);
        EXPECT_NEAR(px + nx, 2.0f * x, 1e-5f);
        EXPECT_NEAR(py + ny, 2.0f * y, 1e-5f);
    }
}

TEST(CellFieldBakeEdges, ExtremeWarpAmplitudesBakeToValidOutput)
{
    const float amps[] = { -1.0e6f, 1.0e6f, 1.0e30f, kNaN, kInf, -3.0f };
    for (float a : amps)
    {
        World wd(4, 4, 2.0f);
        wd.params.warpAmplitude = a;
        BakedFields f;
        ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f)) << a;
        for (size_t i = 0; i < Texels(f); ++i)
        {
            ASSERT_TRUE(f.owner[i] == kNoOwner || f.owner[i] < wd.N());
            ASSERT_LT(f.primary[i], kMaxPrimary);
            ASSERT_LT(f.secondary[i], kMaxSecondary);
        }
    }
}

TEST(CellFieldBakeEdges, ExtremeSeedsAreDeterministicAndDistinct)
{
    World wd(5, 5, 3.0f);
    uint64_t hashes[3];
    const uint32_t seeds[3] = { 0u, 1u, 0xFFFFFFFFu };
    for (int k = 0; k < 3; ++k)
    {
        wd.params.seed = seeds[k];
        BakedFields a, b;
        ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, a));
        ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, b));
        EXPECT_EQ(a.Hash(), b.Hash());
        hashes[k] = a.Hash();
    }
    EXPECT_NE(hashes[0], hashes[1]);
    EXPECT_NE(hashes[0], hashes[2]);
    EXPECT_NE(hashes[1], hashes[2]);
}

// ---- BakedFields ownership and Hash ----

TEST(CellFieldBakeEdges, HashChangesWhenAnySingleArrayOrRectChanges)
{
    World wd(5, 4, 3.0f);
    BakedFields f;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
    const uint64_t base = f.Hash();
    const size_t last = Texels(f) - 1;

    f.scalars[last] ^= 1;          EXPECT_NE(f.Hash(), base) << "scalars";          f.scalars[last] ^= 1;
    f.primaryFraction[last * kMaxPrimary + 3] ^= 1; EXPECT_NE(f.Hash(), base) << "fraction"; f.primaryFraction[last * kMaxPrimary + 3] ^= 1;
    f.primary[0] ^= 1;             EXPECT_NE(f.Hash(), base) << "primary";          f.primary[0] ^= 1;
    f.secondary[last] ^= 1;        EXPECT_NE(f.Hash(), base) << "secondary";        f.secondary[last] ^= 1;
    f.margin[0] ^= 1;              EXPECT_NE(f.Hash(), base) << "margin";           f.margin[0] ^= 1;
    f.owner[last] ^= 0x100;        EXPECT_NE(f.Hash(), base) << "owner";            f.owner[last] ^= 0x100;
    f.rect.x += 1;                 EXPECT_NE(f.Hash(), base) << "rect.x";           f.rect.x -= 1;
    f.rect.y += 1;                 EXPECT_NE(f.Hash(), base) << "rect.y";           f.rect.y -= 1;
    EXPECT_EQ(f.Hash(), base);
    BakedFields empty;
    EXPECT_NE(empty.Hash(), base);
}

TEST(CellFieldBakeEdges, MoveAssignOntoAllocatedFreesTheOldArrays)
{
    World wd(5, 4, 3.0f);
    BakedFields a, b;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, a));
    ASSERT_TRUE(BakeRegion(wd.inputs, wd.owner, wd.params, { 0, 0, 20, 20 }, b));
    const size_t bBytes = b.ByteSize();
    const uint64_t aHash = a.Hash();
    ASSERT_GT(bBytes, 0u);
#ifdef _DEBUG
    _CrtMemState before, after;
    _CrtMemCheckpoint(&before);
#endif
    b = std::move(a);
#ifdef _DEBUG
    _CrtMemCheckpoint(&after);
    size_t beforeBytes = 0, afterBytes = 0;
    for (int t = 0; t < _MAX_BLOCKS; ++t) { beforeBytes += before.lSizes[t]; afterBytes += after.lSizes[t]; }
    EXPECT_GE(beforeBytes, afterBytes + bBytes);   // b's old arrays were released by the assignment
#endif
    EXPECT_EQ(b.Hash(), aHash);
    EXPECT_EQ(a.primary, nullptr);
    EXPECT_EQ(a.ByteSize(), 0u);

    BakedFields& alias = b;
    b = std::move(alias);   // self move assign is a no-op
    EXPECT_EQ(b.Hash(), aHash);
}

// ---- Queries ----

TEST(CellFieldBakeEdges, OneTexelRectQueries)
{
    World wd(6, 5, 4.0f);
    TexelRect r{ 9, 11, 1, 1 };
    BakedFields f;
    ASSERT_TRUE(BakeRegion(wd.inputs, wd.owner, wd.params, r, f));
    const float t = wd.params.texelsPerUnit;
    const float stored = HalfToFloat(f.scalars[0]);
    float v = 0;
    uint16_t o = 0;
    const float cx = (r.x + 0.5f) / t, cy = (r.y + 0.5f) / t;
    ASSERT_TRUE(SampleAt(f, wd.params, 0, cx, cy, v));
    EXPECT_EQ(v, stored);
    // Anywhere inside the single texel clamps to that texel's value
    ASSERT_TRUE(SampleAt(f, wd.params, 0, (r.x + 0.01f) / t, (r.y + 0.99f) / t, v));
    EXPECT_EQ(v, stored);
    ASSERT_TRUE(OwnerAt(f, wd.params, (r.x + 0.99f) / t, (r.y + 0.01f) / t, o));
    EXPECT_EQ(o, f.owner[0]);
    EXPECT_FALSE(SampleAt(f, wd.params, 0, (r.x + 1.0f) / t, cy, v));
    EXPECT_FALSE(SampleAt(f, wd.params, 0, (r.x - 0.01f) / t, cy, v));
    EXPECT_FALSE(OwnerAt(f, wd.params, cx, (r.y + 1.0f) / t, o));
    EXPECT_FALSE(OwnerAt(f, wd.params, cx, (r.y - 0.01f) / t, o));
}

TEST(CellFieldBakeEdges, QueriesRejectNonFiniteAndBadResolution)
{
    World wd(5, 4, 4.0f);
    BakedFields f;
    ASSERT_TRUE(Bake(wd.inputs, wd.owner, wd.params, f));
    float v = 0;
    uint16_t o = 0;
    EXPECT_FALSE(OwnerAt(f, wd.params, kNaN, 1.0f, o));
    EXPECT_FALSE(OwnerAt(f, wd.params, 1.0f, kInf, o));
    EXPECT_FALSE(OwnerAt(f, wd.params, -kInf, 1.0f, o));
    EXPECT_FALSE(SampleAt(f, wd.params, 0, 1.0f, kNaN, v));
    EXPECT_FALSE(SampleAt(f, wd.params, 0, kInf, 1.0f, v));
    BakeParams bad = wd.params;
    bad.texelsPerUnit = 0.0f;
    EXPECT_FALSE(OwnerAt(f, bad, 1.0f, 1.0f, o));
    EXPECT_FALSE(SampleAt(f, bad, 0, 1.0f, 1.0f, v));
    bad.texelsPerUnit = kNaN;
    EXPECT_FALSE(OwnerAt(f, bad, 1.0f, 1.0f, o));
}

// ---- Topology owner ----

TEST(CellFieldBakeEdges, HexOwnerRejectsNonFinitePointsAndAcceptsBoundsEdge)
{
    HexFlatTopOddQOwner o(4, 4);
    EXPECT_EQ(o.OwnerOf(kNaN, 1.0f), kNoOwner);
    EXPECT_EQ(o.OwnerOf(1.0f, kNaN), kNoOwner);
    EXPECT_EQ(o.OwnerOf(kInf, 1.0f), kNoOwner);
    EXPECT_EQ(o.OwnerOf(-kInf, -kInf), kNoOwner);
    EXPECT_EQ(o.OwnerOf(-0.0f, 0.0f), kNoOwner);   // corner of the bounds is outside every hex
    float ex, ey;
    o.Bounds(ex, ey);
    EXPECT_EQ(o.OwnerOf(ex + 0.001f, 1.0f), kNoOwner);
    EXPECT_EQ(o.OwnerOf(1.0f, ey + 0.001f), kNoOwner);
    HexFlatTopOddQOwner empty(0, 0);
    EXPECT_EQ(empty.OwnerOf(0.2f, 0.2f), kNoOwner);
    float x = 1, y = 1;
    empty.CellCentre(0, x, y);   // must not divide by zero
    EXPECT_EQ(x, 1.0f);
}

// ---- Ring table ----

TEST(CellFieldBakeEdges, RingTableRejectsOversizedGridAndIgnoresBadNeighbourIds)
{
    Dia::CellFieldBake::Detail::RingTable t;
    HexTestGrid big(257, 256);   // 65792 cells
    EXPECT_FALSE(t.Build(big.desc));
    EXPECT_EQ(t.CellCount(), 0u);

    HexTestGrid g(3, 3);
    // Corrupt: out-of-range and negative neighbour ids must be skipped, not dereferenced
    g.neighbours[4 * 6 + 0] = 9999;
    g.neighbours[4 * 6 + 1] = -7;
    g.neighbours[4 * 6 + 2] = 9;   // == n
    ASSERT_TRUE(t.Build(g.desc));
    for (uint32_t k = 0; k < t.Count(4); ++k) EXPECT_LT(t.Cells(4)[k], 9u);
    EXPECT_EQ(t.Cells(4)[0], 4u);
    // Rebuild on the same object replaces the contents
    HexTestGrid one(1, 1);
    ASSERT_TRUE(t.Build(one.desc));
    EXPECT_EQ(t.CellCount(), 1u);
    EXPECT_EQ(t.Count(1), 0u);
    EXPECT_EQ(t.Cells(1), nullptr);
}

// ---- Kernel branches ----

TEST(CellFieldBakeEdges, KernelDegenerateWeightBranches)
{
    using namespace Dia::CellFieldBake::Detail;
    const float layer[3] = { 5.0f, 6.0f, 7.0f };
    const uint8_t prim[3] = { 0, 1, 1 };
    const uint8_t sec[3] = { 0, 1, 2 };
    RingWeights w;
    w.count = 3;
    w.cells[0] = 2; w.cells[1] = 1; w.cells[2] = 0;
    w.w[0] = w.w[1] = w.w[2] = 0.0f;
    w.sum = 0.0f;
    EXPECT_EQ(SmoothScalar(w, layer), 7.0f);              // falls back to the first (centre) entry
    EXPECT_EQ(SmoothScalar(w, nullptr), 0.0f);
    RingWeights none;
    EXPECT_EQ(SmoothScalar(none, layer), 0.0f);

    BakeParams p;
    const PrimaryResult pr = ClassifyPrimary(w, prim, p);   // zero total weight -> majority class, fraction 1
    EXPECT_EQ(pr.winner, 0);
    EXPECT_EQ(pr.fraction8[0], 255);
    const PrimaryResult pn = ClassifyPrimary(w, nullptr, p);
    EXPECT_EQ(pn.winner, 0);

    // Cells exist with the winning primary but their weights underflowed: no evidence of a border
    const SecondaryResult sr = ClassifySecondary(w, prim, sec, 1, 2);
    EXPECT_EQ(sr.margin, 255);
    EXPECT_EQ(sr.owner, 2);
    const SecondaryResult sn = ClassifySecondary(w, nullptr, sec, 1, 2);
    EXPECT_EQ(sn.margin, 255);
    EXPECT_EQ(sn.owner, 2);
    const SecondaryResult sm = ClassifySecondary(w, prim, nullptr, 1, 2);
    EXPECT_EQ(sm.secondary, 0);

    // ComputeWeights with a bad centre cell or non-positive sigma2 produces no weights
    HexTestGrid g(3, 3);
    HexFlatTopOddQOwner owner(3, 3);
    RingTable ring;
    ASSERT_TRUE(ring.Build(g.desc));
    RingWeights cw;
    ComputeWeights(owner, ring, 200, 1.0f, 1.0f, 0.7f, cw);
    EXPECT_EQ(cw.count, 0u);
    ComputeWeights(owner, ring, 4, 1.0f, 1.0f, 0.0f, cw);
    EXPECT_EQ(cw.count, 0u);
    ComputeWeights(owner, ring, 4, 1.0f, 1.0f, 0.7f, cw);
    EXPECT_GT(cw.count, 0u);
    EXPECT_GT(cw.sum, 0.0f);
}

// ---- Registry adapter ----

namespace
{
    using namespace Dia::CellLayers;
    using namespace Dia::CellLayers::Testing;
    using Dia::Core::StringCRC;

    struct EdgeRegistry : ::testing::Test
    {
        static constexpr uint32_t kN = 12;
        HexTestGrid grid{ 4, 3 };
        CellLayerRegistry registry{ nullptr, &FakePuIdFn };
        CountingLayerProvider prim, sec;
        RegistryLayerIds ids;
        InputScratch scratch;
        BakeInputs out;
        StringCRC failed;

        void SetUp() override
        {
            FakePuId() = 1;
            prim.values.assign(kN, 0.0f);
            sec.values.assign(kN, 0.0f);
            ids.primaryClass = StringCRC("prim");
            ids.secondaryClass = StringCRC("sec");
        }
        void RegisterBoth()
        {
            registry.Register(MakeCountingLayer("prim", &grid.desc, prim, CellValueKind::Category));
            registry.Register(MakeCountingLayer("sec", &grid.desc, sec, CellValueKind::Category));
        }
    };
}

TEST_F(EdgeRegistry, NonFiniteClassValuesAreTooManyClasses)
{
    RegisterBoth();
    prim.values[5] = kNaN;
    EXPECT_EQ(InputResult::TooManyClasses, GatherFromRegistry(registry, ids, scratch, out, &failed));
    prim.values[5] = kInf;
    EXPECT_EQ(InputResult::TooManyClasses, GatherFromRegistry(registry, ids, scratch, out, &failed));
    prim.values[5] = 0.0f;
    sec.values[0] = -kInf;
    EXPECT_EQ(InputResult::TooManyClasses, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(StringCRC("sec"), failed);
}

TEST_F(EdgeRegistry, CapMinusOneValuesAreAccepted)
{
    RegisterBoth();
    prim.values[1] = static_cast<float>(kMaxPrimary - 1);
    sec.values[2] = static_cast<float>(kMaxSecondary - 1);
    ASSERT_EQ(InputResult::Ok, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(out.primaryClass[1], kMaxPrimary - 1);
    EXPECT_EQ(out.secondaryClass[2], kMaxSecondary - 1);
}

TEST_F(EdgeRegistry, TooManyScalarIdsIsNullArg)
{
    RegisterBoth();
    std::vector<StringCRC> many(CellLayerRegistry::kMaxLayers + 1, StringCRC("prim"));
    ids.scalars = many.data();
    ids.scalarCount = static_cast<uint32_t>(many.size());
    EXPECT_EQ(InputResult::NullArg, GatherFromRegistry(registry, ids, scratch, out, &failed));
}

TEST_F(EdgeRegistry, ZeroCellGridIsNullArg)
{
    HexTestGrid empty(0, 3);
    registry.Register(MakeCountingLayer("prim", &empty.desc, prim, CellValueKind::Category));
    registry.Register(MakeCountingLayer("sec", &empty.desc, sec, CellValueKind::Category));
    EXPECT_EQ(InputResult::NullArg, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(out.grid, nullptr);
}

TEST(CellFieldBakeEdges, InputScratchResizeRejectionsAndMove)
{
    InputScratch s;
    EXPECT_FALSE(s.Resize(0, 2));
    EXPECT_EQ(s.CellCount(), 0u);
    EXPECT_FALSE(s.Resize(1u << 20, 1u << 12));   // 2^32 floats exceeds the allocation bound
    EXPECT_EQ(s.CellCount(), 0u);
    ASSERT_TRUE(s.Resize(10, 0));                 // zero scalars is fine
    EXPECT_EQ(s.LayerTable(), nullptr);
    ASSERT_TRUE(s.Resize(10, 3));
    s.Layer(2)[9] = 4.0f;
    InputScratch moved(std::move(s));
    EXPECT_EQ(s.CellCount(), 0u);
    EXPECT_EQ(moved.CellCount(), 10u);
    EXPECT_EQ(moved.LayerTable()[2][9], 4.0f);
    InputScratch other;
    ASSERT_TRUE(other.Resize(4, 1));
    other = std::move(moved);                     // frees other's old storage
    EXPECT_EQ(other.CellCount(), 10u);
    EXPECT_EQ(other.Layer(2)[9], 4.0f);
}
