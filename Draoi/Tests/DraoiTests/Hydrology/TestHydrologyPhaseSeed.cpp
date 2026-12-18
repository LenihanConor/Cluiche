// Hydrology data AC 19: HydrologySimulation::ApplyPhaseSeed.
// Grid: MakeTwoLakesDryBasinRiver (10x8). Working basins 0 and 1 are lakes (column x=1 and x=4, rows 1..4, beds
// 8.0 / 7.5 / 7.5 / 8.5, spill 9), working basin 2 is a dry basin (column x=8). Depth scale 20, so each lake's
// capacity is (1 + 1.5 + 1.5 + 0.5) * 20 = 90 and V(8.0) = 20, V(8.5) = 50.
#include <gtest/gtest.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <cstring>
#include <vector>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;
using Dia::Core::Containers::DynamicArray;
using Dia::Core::Containers::String256;

namespace T = Draoi::HexWorld::Testing;

namespace
{
constexpr uint32_t kCells = 80;   // 10 x 8

uint32_t Cell(uint32_t x, uint32_t y) { return y * 10 + x; }

HydrologyParameters Params(float lakeSeedCold = 0.6f)
{
    HydrologyParameters p = MakeTestParameters(T::ShippedBiomeRegistry());
    p.spinupLakeSeedCold = lakeSeedCold;
    p.spinupGlacierSeedMax = 1.0f;
    p.glacierOnsetYears = 3;
    return p;
}

bool Init(HydrologySimulation& sim, const HydrologyParameters& p)
{
    String256 err;
    // Blank() uses biome index 0, which may be the Ocean role; make the whole grid grassland.
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    const BiomeIndex land = T::B("Biome.Grassland");
    for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = land;
    return sim.Initialise(t, p, T::ShippedBiomeRegistry(), err);
}

template <class A>
bool Same(const A& a, const A& b)
{
    if (a.Size() != b.Size()) return false;
    return a.Size() == 0 || std::memcmp(&a[0], &b[0], a.Size() * sizeof(a[0])) == 0;
}

bool SameFields(const HydrologyFields& a, const HydrologyFields& b)
{
    return Same(a.surfaceWater, b.surfaceWater) && Same(a.soilMoisture, b.soilMoisture) && Same(a.groundWater, b.groundWater) &&
           Same(a.riverStore, b.riverStore) && Same(a.riverFlow, b.riverFlow) && Same(a.meanFlow, b.meanFlow) &&
           Same(a.ice, b.ice) && Same(a.glacier, b.glacier) && Same(a.openWater, b.openWater) &&
           Same(a.inundatedWeeks, b.inundatedWeeks) && Same(a.exposedWeeks, b.exposedWeeks) && Same(a.snowYears, b.snowYears) &&
           Same(a.lowFlowWeeks, b.lowFlowWeeks) && Same(a.glacierWeeks, b.glacierWeeks) &&
           Same(a.glacierFreeWeeks, b.glacierFreeWeeks) && Same(a.glacierEligible, b.glacierEligible) &&
           Same(a.flooded, b.flooded) && Same(a.passability, b.passability);
}

bool SameBasins(const BasinState& a, const BasinState& b)
{
    return Same(a.volume, b.volume) && Same(a.iceFraction, b.iceFraction) && Same(a.level, b.level);
}

std::vector<float> Uniform(float v) { return std::vector<float>(kCells, v); }
}

TEST(HydrologyInitialisePhaseSeed, NonUniformColdnessSeedsBasinsFromMeanAndMaskedCellsFromOwnValue)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, Params()));
    ASSERT_EQ(sim.WorkingBasins().Size(), 3u);

    std::vector<float> cold = Uniform(0.0f);
    cold[Cell(1, 1)] = 0.2f; cold[Cell(1, 2)] = 0.4f; cold[Cell(1, 3)] = 0.6f; cold[Cell(1, 4)] = 0.8f;   // mean 0.5
    for (uint32_t y = 1; y <= 4; ++y) cold[Cell(4, y)] = 1.0f;                                           // mean 1.0
    for (uint32_t y = 1; y <= 4; ++y) cold[Cell(8, y)] = 1.0f;                                           // dry basin
    cold[Cell(6, 6)] = 0.4f; cold[Cell(5, 5)] = 0.7f; cold[Cell(2, 2)] = 0.9f;
    std::vector<uint8_t> mask(kCells, 0);
    mask[Cell(6, 6)] = 1; mask[Cell(5, 5)] = 1; mask[Cell(1, 1)] = 1;

    sim.ApplyPhaseSeed(cold.data(), mask.data());

    EXPECT_NEAR(sim.Basins().volume[0], 90.0f * (1.0f - 0.4f * 0.5f), 1e-3f);   // 72
    EXPECT_NEAR(sim.Basins().volume[1], 90.0f * 0.6f, 1e-3f);                    // 54
    EXPECT_FLOAT_EQ(sim.Basins().volume[2], 0.0f);                               // dry basin untouched
    EXPECT_NEAR(sim.Fields().glacier[Cell(6, 6)], 0.4f, 1e-6f);
    EXPECT_NEAR(sim.Fields().glacier[Cell(5, 5)], 0.7f, 1e-6f);
    EXPECT_NEAR(sim.Fields().glacier[Cell(1, 1)], 0.2f, 1e-6f);
    for (uint32_t c : { Cell(6, 6), Cell(5, 5), Cell(1, 1) })
    {
        EXPECT_EQ(sim.Fields().snowYears[c], 3u);
        EXPECT_EQ(sim.Fields().glacierEligible[c], 1u);
    }
    EXPECT_FLOAT_EQ(sim.Fields().glacier[Cell(2, 2)], 0.0f);                    // coldness 0.9 but not masked
    EXPECT_EQ(sim.Fields().snowYears[Cell(2, 2)], 0u);
    EXPECT_EQ(sim.Fields().glacierEligible[Cell(2, 2)], 0u);
}

TEST(HydrologyInitialisePhaseSeed, ZeroColdnessAndNullMaskIsByteIdenticalToFreshInitialise)
{
    HydrologySimulation fresh, zero, nulls;
    ASSERT_TRUE(Init(fresh, Params()));
    ASSERT_TRUE(Init(zero, Params()));
    ASSERT_TRUE(Init(nulls, Params()));

    const std::vector<float> cold = Uniform(0.0f);
    zero.ApplyPhaseSeed(cold.data(), nullptr);
    nulls.ApplyPhaseSeed(nullptr, nullptr);

    EXPECT_TRUE(SameFields(fresh.Fields(), zero.Fields()));
    EXPECT_TRUE(SameBasins(fresh.Basins(), zero.Basins()));
    EXPECT_TRUE(SameFields(fresh.Fields(), nulls.Fields()));
    EXPECT_TRUE(SameBasins(fresh.Basins(), nulls.Basins()));
}

TEST(HydrologyInitialisePhaseSeed, FullColdnessSeedsLakesAndMaskedGlaciersOnly)
{
    HydrologyParameters p = Params(0.6f);
    p.spinupGlacierSeedMax = 5.0f;
    HydrologySimulation big;
    ASSERT_TRUE(Init(big, p));

    const std::vector<float> cold = Uniform(1.0f);
    std::vector<uint8_t> mask(kCells, 0);
    mask[Cell(3, 6)] = 1; mask[Cell(9, 0)] = 1;
    big.ApplyPhaseSeed(cold.data(), mask.data());

    EXPECT_NEAR(big.Basins().volume[0], 90.0f * 0.6f, 1e-3f);
    EXPECT_NEAR(big.Basins().volume[1], 90.0f * 0.6f, 1e-3f);
    EXPECT_FLOAT_EQ(big.Basins().volume[2], 0.0f);
    for (uint32_t c = 0; c < kCells; ++c)
    {
        const bool masked = mask[c] != 0;
        EXPECT_FLOAT_EQ(big.Fields().glacier[c], masked ? 5.0f : 0.0f) << c;
        EXPECT_EQ(big.Fields().snowYears[c], masked ? 3u : 0u) << c;
        EXPECT_EQ(big.Fields().glacierEligible[c], masked ? 1u : 0u) << c;
    }
}

TEST(HydrologyInitialisePhaseSeed, HalfColdnessSeedsTheMidpoint)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, Params(0.6f)));
    const std::vector<float> cold = Uniform(0.5f);
    std::vector<uint8_t> mask(kCells, 0);
    mask[Cell(6, 6)] = 1;
    sim.ApplyPhaseSeed(cold.data(), mask.data());

    EXPECT_NEAR(sim.Basins().volume[0], 90.0f * 0.8f, 1e-3f);   // midpoint of 1.0 and 0.6
    EXPECT_NEAR(sim.Basins().volume[1], 90.0f * 0.8f, 1e-3f);
    EXPECT_NEAR(sim.Fields().glacier[Cell(6, 6)], 0.5f, 1e-6f);
}

TEST(HydrologyInitialisePhaseSeed, NullMaskSeedsNoGlacier)
{
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, Params()));
    const std::vector<float> cold = Uniform(1.0f);
    sim.ApplyPhaseSeed(cold.data(), nullptr);

    for (uint32_t c = 0; c < kCells; ++c)
    {
        EXPECT_FLOAT_EQ(sim.Fields().glacier[c], 0.0f) << c;
        EXPECT_EQ(sim.Fields().snowYears[c], 0u) << c;
        EXPECT_EQ(sim.Fields().glacierEligible[c], 0u) << c;
    }
    EXPECT_NEAR(sim.Basins().volume[0], 54.0f, 1e-3f);   // lakes still seeded
}

TEST(HydrologyInitialisePhaseSeed, LevelOpenWaterAndPassabilityAreRederived)
{
    // lake_seed_cold 0.2 at coldness 1: volume 18, below V(8.0) = 20, so the level is 7.5 + 18 / (2 cells * 20) = 7.95.
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, Params(0.2f)));
    // Fresh: level 9 (full), every footprint cell inundated and deep (depth * 20 > 0.5).
    EXPECT_NEAR(sim.Basins().level[0], 9.0f, 1e-4f);
    for (uint32_t y = 1; y <= 4; ++y)
    {
        EXPECT_EQ(sim.Fields().passability[Cell(1, y)], static_cast<uint8_t>(Passability::Deep));
        EXPECT_FLOAT_EQ(sim.Fields().openWater[Cell(1, y)], 1.0f);
    }

    const std::vector<float> cold = Uniform(1.0f);
    sim.ApplyPhaseSeed(cold.data(), nullptr);

    EXPECT_NEAR(sim.Basins().volume[0], 18.0f, 1e-3f);
    EXPECT_NEAR(sim.Basins().level[0], 7.95f, 1e-4f);
    EXPECT_NEAR(sim.Basins().level[1], 7.95f, 1e-4f);
    // Beds 8.0, 7.5, 7.5, 8.5 at rows 1..4: only the two 7.5 cells stay under water (depth 0.45 * 20 = 9 -> deep).
    const uint8_t expectPass[4] = { static_cast<uint8_t>(Passability::Dry), static_cast<uint8_t>(Passability::Deep),
                                    static_cast<uint8_t>(Passability::Deep), static_cast<uint8_t>(Passability::Dry) };
    const float expectOpen[4] = { 0.0f, 1.0f, 1.0f, 0.0f };
    for (uint32_t i = 0; i < 4; ++i)
        for (uint32_t x : { 1u, 4u })
        {
            EXPECT_EQ(sim.Fields().passability[Cell(x, 1 + i)], expectPass[i]) << x << "," << 1 + i;
            EXPECT_FLOAT_EQ(sim.Fields().openWater[Cell(x, 1 + i)], expectOpen[i]) << x << "," << 1 + i;
        }
}

TEST(HydrologyInitialisePhaseSeed, ColdnessOutsideZeroToOneIsClamped)
{
    HydrologySimulation high, one, low, zero;
    ASSERT_TRUE(Init(high, Params()));
    ASSERT_TRUE(Init(one, Params()));
    ASSERT_TRUE(Init(low, Params()));
    ASSERT_TRUE(Init(zero, Params()));
    std::vector<uint8_t> mask(kCells, 0);
    mask[Cell(6, 6)] = 1;

    const std::vector<float> c5 = Uniform(5.0f), c1 = Uniform(1.0f), cm = Uniform(-3.0f), c0 = Uniform(0.0f);
    high.ApplyPhaseSeed(c5.data(), mask.data());
    one.ApplyPhaseSeed(c1.data(), mask.data());
    low.ApplyPhaseSeed(cm.data(), mask.data());
    zero.ApplyPhaseSeed(c0.data(), mask.data());

    EXPECT_TRUE(SameFields(high.Fields(), one.Fields()));
    EXPECT_TRUE(SameBasins(high.Basins(), one.Basins()));
    EXPECT_TRUE(SameFields(low.Fields(), zero.Fields()));
    EXPECT_TRUE(SameBasins(low.Basins(), zero.Basins()));
    EXPECT_FLOAT_EQ(high.Fields().glacier[Cell(6, 6)], 1.0f);
    EXPECT_FLOAT_EQ(low.Fields().glacier[Cell(6, 6)], 0.0f);
}

TEST(HydrologyInitialisePhaseSeed, NonLakeBasinsAreUnchanged)
{
    HydrologySimulation fresh, sim;
    ASSERT_TRUE(Init(fresh, Params()));
    ASSERT_TRUE(Init(sim, Params()));
    const std::vector<float> cold = Uniform(1.0f);
    sim.ApplyPhaseSeed(cold.data(), nullptr);

    EXPECT_FLOAT_EQ(sim.Basins().volume[2], fresh.Basins().volume[2]);
    EXPECT_FLOAT_EQ(sim.Basins().level[2], fresh.Basins().level[2]);
    EXPECT_FLOAT_EQ(sim.Basins().iceFraction[2], fresh.Basins().iceFraction[2]);
    EXPECT_NE(sim.Basins().volume[0], fresh.Basins().volume[0]);
}

TEST(HydrologyInitialisePhaseSeed, SoilGroundWaterChannelStoresAndIceAreUntouched)
{
    HydrologySimulation fresh, sim;
    ASSERT_TRUE(Init(fresh, Params()));
    ASSERT_TRUE(Init(sim, Params()));
    const std::vector<float> cold = Uniform(1.0f);
    std::vector<uint8_t> mask(kCells, 1);
    sim.ApplyPhaseSeed(cold.data(), mask.data());

    EXPECT_TRUE(Same(sim.Fields().soilMoisture, fresh.Fields().soilMoisture));
    EXPECT_TRUE(Same(sim.Fields().groundWater, fresh.Fields().groundWater));
    EXPECT_TRUE(Same(sim.Fields().surfaceWater, fresh.Fields().surfaceWater));
    EXPECT_TRUE(Same(sim.Fields().riverStore, fresh.Fields().riverStore));
    EXPECT_TRUE(Same(sim.Fields().riverFlow, fresh.Fields().riverFlow));
    EXPECT_TRUE(Same(sim.Fields().meanFlow, fresh.Fields().meanFlow));
    EXPECT_TRUE(Same(sim.Fields().ice, fresh.Fields().ice));
    EXPECT_TRUE(Same(sim.Fields().flooded, fresh.Fields().flooded));
    EXPECT_TRUE(Same(sim.Basins().iceFraction, fresh.Basins().iceFraction));
    EXPECT_GT(sim.Fields().soilMoisture[Cell(6, 6)], 0.0f);   // the assertion above is not vacuous
}

TEST(HydrologyInitialisePhaseSeed, BeforeInitialiseIsASafeNoOp)
{
    HydrologySimulation sim;
    const std::vector<float> cold = Uniform(1.0f);
    const std::vector<uint8_t> mask(kCells, 1);
    sim.ApplyPhaseSeed(cold.data(), mask.data());
    sim.ApplyPhaseSeed(nullptr, nullptr);
    EXPECT_FALSE(sim.IsInitialised());
    EXPECT_EQ(sim.Fields().CellCount(), 0u);

    // A rejected Initialise leaves it un-initialised, so the seed is still a no-op.
    String256 err;
    EXPECT_FALSE(sim.Initialise(MakeFlowCycle(), Params(), T::ShippedBiomeRegistry(), err));
    sim.ApplyPhaseSeed(cold.data(), mask.data());
    EXPECT_FALSE(sim.IsInitialised());
}
