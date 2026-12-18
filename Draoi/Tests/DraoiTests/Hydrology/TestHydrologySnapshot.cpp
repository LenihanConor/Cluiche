// Hydrology feature 3 task 7: HydrologySnapshot accessors on hand-set fields.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (AC 42 formula, 44 snapshot, 46, 46a)
// Grid: MakeTwoLakesDryBasinRiver (10x8); river chain cells start at (2,7); lake basin 0 footprint is column x=1 rows 1..4.
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/HydrologySnapshot.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestAccess.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace T = Draoi::HexWorld::Testing;

    constexpr uint32_t kRiverCell = 7 * 10 + 2;   // (2,7), isRiver
    constexpr uint32_t kLandCell  = 0;            // (0,0), no river, no basin
    constexpr uint32_t kLakeCell  = 1 * 10 + 1;   // (1,1), lake basin 0 footprint

    struct Fixture
    {
        HydrologyParameters p = MakeTestParameters(T::ShippedBiomeRegistry());
        HydrologySimulation sim;
        BiomeIndex land = T::B("Biome.Grassland");

        Fixture(float depthMult = 1.0f)
        {
            Dia::Core::Containers::String256 err;
            HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
            for (uint32_t c = 0; c < t.biome.Size(); ++c) { t.biome[c] = land; t.soilDepthMult[c] = depthMult; }
            EXPECT_TRUE(sim.Initialise(t, p, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
        }
        HydrologyFields& F() { return Hydrology::Testing::MutableFields(sim); }
        HydrologySnapshot Snap() const { return HydrologySnapshot(sim, p); }
    };
}

TEST(HydrologySnapshotReady, EmptyBeforeInitialise)
{
    HydrologySimulation sim;
    HydrologyParameters p = MakeTestParameters(T::ShippedBiomeRegistry());
    EXPECT_EQ(HydrologySnapshot(sim, p).GetCellCount(), 0u);
    EXPECT_EQ(HydrologySnapshot().GetCellCount(), 0u);
}

TEST(HydrologySnapshotReady, SizesAndWeekAfterInitialise)
{
    Fixture f;
    f.sim.SetCommittedWeek(17);
    const HydrologySnapshot s = f.Snap();
    EXPECT_EQ(s.GetCellCount(), 80u);
    EXPECT_EQ(s.GetBasinCount(), f.sim.WorkingBasins().Size());
    EXPECT_EQ(s.GetWeek(), 17u);
}

TEST(HydrologySnapshotSoil, RawStoreAndNormalisedMoisture)
{
    Fixture f;
    const float cap = f.sim.EffectiveSoilCapacity()[kLandCell];
    ASSERT_GT(cap, 0.0f);
    f.F().soilMoisture[kLandCell] = 0.5f * cap;
    EXPECT_FLOAT_EQ(f.Snap().SoilStore(kLandCell), 0.5f * cap);
    EXPECT_NEAR(f.Snap().SoilMoisture(kLandCell), 0.5f, 1e-5f);
    f.F().soilMoisture[kLandCell] = 5.0f * cap;
    EXPECT_FLOAT_EQ(f.Snap().SoilMoisture(kLandCell), 1.0f);
    EXPECT_FLOAT_EQ(f.Snap().SoilStore(kLandCell), 5.0f * cap);
}

TEST(HydrologySnapshotSoil, DivisorIncludesDepthMultiplier)
{
    Fixture f(2.0f);
    const float base = f.p.soilCapacity[f.land];
    ASSERT_GT(base, 0.0f);
    f.F().soilMoisture[kLandCell] = base;   // half of base * 2
    EXPECT_NEAR(f.Snap().SoilMoisture(kLandCell), 0.5f, 1e-5f);
}

TEST(HydrologySnapshotSoil, ZeroCapacityBiomeIsZero)
{
    Fixture f;
    f.p.soilCapacity[f.land] = 0.0f;
    HydrologySimulation sim;
    Dia::Core::Containers::String256 err;
    HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = f.land;
    ASSERT_TRUE(sim.Initialise(t, f.p, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
    Hydrology::Testing::MutableFields(sim).soilMoisture[kLandCell] = 3.0f;
    EXPECT_FLOAT_EQ(HydrologySnapshot(sim, f.p).SoilMoisture(kLandCell), 0.0f);
}

TEST(HydrologySnapshotSoil, InundatedCellIsOne)
{
    Fixture f;
    Hydrology::Testing::MutableBasins(f.sim).level[0] = 100.0f;
    Hydrology::Testing::SimulationAccess::BuildInundated(f.sim);
    ASSERT_NE(f.sim.Inundated()[kLakeCell], 0);
    EXPECT_FLOAT_EQ(f.Snap().SoilMoisture(kLakeCell), 1.0f);
}

// The snapshot is the committed week: a Capture that changes the live soil capacity (or applies a biome edit) must not show
// through a snapshot until Commit.
TEST(HydrologySnapshotCommitted, SoilCapacityLatchedByCaptureIsInvisibleUntilCommit)
{
    Fixture f;
    const float before = f.sim.EffectiveSoilCapacity()[kLandCell];
    ASSERT_GT(before, 0.0f);
    f.F().soilMoisture[kLandCell] = 0.5f * before;
    ASSERT_NEAR(f.Snap().SoilMoisture(kLandCell), 0.5f, 1e-5f);

    HydrologyLatch latch;
    latch.params = f.p;
    latch.params.soilCapacity[f.land] = 2.0f * f.p.soilCapacity[f.land];
    f.sim.Capture(latch);
    ASSERT_TRUE(f.sim.IsStepInFlight());
    EXPECT_FLOAT_EQ(before, f.sim.EffectiveSoilCapacity()[kLandCell]) << "the committed capacity, not the working one";
    EXPECT_NEAR(f.Snap().SoilMoisture(kLandCell), 0.5f, 1e-5f) << "snapshot taken between Capture and Commit";

    f.sim.Commit();
    EXPECT_FLOAT_EQ(2.0f * before, f.sim.EffectiveSoilCapacity()[kLandCell]);
    EXPECT_NEAR(f.Snap().SoilMoisture(kLandCell), 0.25f, 1e-5f);
}

TEST(HydrologySnapshotWetness, FormulaAndClamp)
{
    Fixture f;
    const float cap = f.sim.EffectiveSoilCapacity()[kLandCell];
    f.F().soilMoisture[kLandCell] = 0.5f * cap;
    f.F().surfaceWater[kLandCell] = 0.5f * f.p.wetnessSurfaceScale;
    EXPECT_NEAR(f.Snap().SurfaceWetness(kLandCell), 0.5f + f.p.wetnessSoilWeight * 0.5f, 1e-5f);
    f.F().surfaceWater[kLandCell] = 10.0f * f.p.wetnessSurfaceScale;
    EXPECT_FLOAT_EQ(f.Snap().SurfaceWetness(kLandCell), 1.0f);
    f.F().surfaceWater[kLandCell] = 0.0f;
    f.F().soilMoisture[kLandCell] = 0.0f;
    EXPECT_FLOAT_EQ(f.Snap().SurfaceWetness(kLandCell), 0.0f);
}

TEST(HydrologySnapshotRiverState, Table)
{
    Fixture f;
    const float ice = f.p.freezeIceCrossingMin, lowF = f.p.riverLowFlowFraction, bank = f.p.floodBankfullFactor, minF = f.p.floodMinFlow;
    ASSERT_GT(ice, 0.0f);
    ASSERT_LT(lowF, 0.7f);
    struct Row { float flow, mean, iceV; RiverState expect; const char* name; };
    const float m = 10.0f * minF + 1.0f;   // well above the min_flow floor
    const Row rows[] = {
        { 0.5f * lowF * m,        m, 0.0f, RiverState::Dry,    "dry" },
        { 0.5f * lowF * m,        m, ice,  RiverState::Frozen, "frozen wins over dry" },
        { 0.5f * (lowF + 0.7f) * m, m, 0.0f, RiverState::Low,   "low" },
        { 0.7f * m,               m, 0.0f, RiverState::Normal, "normal at 0.7" },
        { m,                      m, 0.0f, RiverState::Normal, "normal at mean" },
        { bank * m,               m, 0.0f, RiverState::Normal, "normal at bankfull" },
        { bank * m * 1.01f,       m, 0.0f, RiverState::Flood,  "flood" },
        { bank * m * 1.01f,       m, ice,  RiverState::Frozen, "frozen wins over flood" },
        { bank * minF * 1.01f,    0.0f, 0.0f, RiverState::Flood,  "min_flow floor: above bankfull of floor" },
        { bank * minF * 0.99f,    0.0f, 0.0f, RiverState::Normal, "min_flow floor: below bankfull of floor" },
    };
    for (const Row& r : rows)
    {
        f.F().riverFlow[kRiverCell] = r.flow;
        f.F().meanFlow[kRiverCell] = r.mean;
        f.F().ice[kRiverCell] = r.iceV;
        EXPECT_EQ(f.Snap().RiverState(kRiverCell), r.expect) << r.name;
    }
}

TEST(HydrologySnapshotRiverState, NonRiverCellIsNormal)
{
    Fixture f;
    f.F().riverFlow[kLandCell] = 0.0f;
    f.F().meanFlow[kLandCell] = 5.0f;
    EXPECT_EQ(f.Snap().RiverState(kLandCell), RiverState::Normal);
}
