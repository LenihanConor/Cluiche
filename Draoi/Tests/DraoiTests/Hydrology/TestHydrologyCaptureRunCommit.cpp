// Hydrology feature 3 task 5: Capture / Run / Commit split of HydrologySimulation::Step.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (AC 65)
#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyLatch.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace T = Draoi::HexWorld::Testing;

    struct Rig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        Dia::ParallelExecutor::SerialExecutor ex;
        std::vector<float> water, temp;
        WaterInput in;

        explicit Rig(const HydrologyTerrain& t)
        {
            const bool ok = sim.Initialise(t, params, T::ShippedBiomeRegistry(), err);
            EXPECT_TRUE(ok) << err.AsCStr();
            const uint32_t n = static_cast<uint32_t>(t.width) * t.height;
            water.assign(n, 0.7f);
            temp.assign(n, 0.6f);
            in.waterToGround = water.data();
            in.temperature = temp.data();
        }
    };

    template <typename A>
    bool SameArray(const A& a, const A& b)
    {
        if (a.Size() != b.Size()) return false;
        return a.Size() == 0 || std::memcmp(&a[0], &b[0], a.Size() * sizeof(a[0])) == 0;
    }

    bool SameFields(const HydrologyFields& a, const HydrologyFields& b)
    {
        return SameArray(a.surfaceWater, b.surfaceWater) && SameArray(a.soilMoisture, b.soilMoisture) &&
               SameArray(a.groundWater, b.groundWater) && SameArray(a.riverStore, b.riverStore) &&
               SameArray(a.riverFlow, b.riverFlow) && SameArray(a.meanFlow, b.meanFlow) && SameArray(a.ice, b.ice) &&
               SameArray(a.glacier, b.glacier) && SameArray(a.openWater, b.openWater) &&
               SameArray(a.inundatedWeeks, b.inundatedWeeks) && SameArray(a.exposedWeeks, b.exposedWeeks) &&
               SameArray(a.snowYears, b.snowYears) && SameArray(a.lowFlowWeeks, b.lowFlowWeeks) &&
               SameArray(a.glacierWeeks, b.glacierWeeks) && SameArray(a.glacierFreeWeeks, b.glacierFreeWeeks) &&
               SameArray(a.glacierEligible, b.glacierEligible) && SameArray(a.flooded, b.flooded) &&
               SameArray(a.passability, b.passability);
    }

    bool SameBasins(const BasinState& a, const BasinState& b)
    {
        return SameArray(a.volume, b.volume) && SameArray(a.iceFraction, b.iceFraction) && SameArray(a.level, b.level);
    }

    HydrologyLatch NeutralLatch(const HydrologyParameters& p)
    {
        HydrologyLatch l;
        l.params = p;
        l.biomeEdits.Reserve(8);
        return l;
    }

    // A cell (the first one) and a different valid biome for it.
    bool PickEdit(const Rig& r, uint32_t& cell, BiomeIndex& biome)
    {
        const HydrologyTerrain& t = r.sim.Terrain();
        const uint32_t count = T::ShippedBiomeRegistry().Count();
        cell = 0;
        for (BiomeIndex b = 0; b < count; ++b)
            if (b != t.biome[cell] && b != r.sim.OceanBiome() && b != r.sim.LakeBiome()) { biome = b; return true; }
        return false;
    }
}

TEST(HydrologyCaptureRunCommitEquivalence, StepEqualsCaptureRunCommitOverManyWeeks)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig a(t), b(t);
    for (uint32_t w = 0; w < 12; ++w)
    {
        a.in.week = b.in.week = static_cast<uint8_t>(w % 52);
        a.sim.Step(a.params, a.in, a.ex);
        b.sim.Capture(NeutralLatch(b.params));
        b.sim.Run(b.in, b.ex);
        b.sim.Commit();
        ASSERT_TRUE(SameFields(a.sim.Fields(), b.sim.Fields())) << "week " << w;
        ASSERT_TRUE(SameBasins(a.sim.Basins(), b.sim.Basins())) << "week " << w;
        ASSERT_EQ(std::memcmp(&a.sim.LastTotals().error, &b.sim.LastTotals().error, sizeof(double)), 0) << "week " << w;
    }
}

TEST(HydrologyCaptureRunCommitEquivalence, LiveParameterChangeAppliesAtCapture)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig a(t), b(t);
    a.params.evapEtRate *= 2.0f;
    b.params.evapEtRate *= 2.0f;
    a.sim.Step(a.params, a.in, a.ex);
    b.sim.Capture(NeutralLatch(b.params));
    b.sim.Run(b.in, b.ex);
    b.sim.Commit();
    EXPECT_TRUE(SameFields(a.sim.Fields(), b.sim.Fields()));
    EXPECT_TRUE(SameBasins(a.sim.Basins(), b.sim.Basins()));
}

TEST(HydrologyCaptureRunCommitLifecycle, CommittedStateUnchangedUntilCommit)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig r(t);
    r.sim.Step(r.params, r.in, r.ex);   // non-trivial committed state
    HydrologyFields before = r.sim.Fields();
    BasinState basinsBefore = r.sim.Basins();
    EXPECT_FALSE(r.sim.IsStepInFlight());

    r.sim.Capture(NeutralLatch(r.params));
    EXPECT_TRUE(r.sim.IsStepInFlight());
    EXPECT_TRUE(SameFields(r.sim.Fields(), before));
    r.sim.Run(r.in, r.ex);
    EXPECT_TRUE(SameFields(r.sim.Fields(), before)) << "Run must not touch the committed fields";
    EXPECT_TRUE(SameBasins(r.sim.Basins(), basinsBefore));
    EXPECT_FALSE(SameFields(r.sim.WorkingFields(), before)) << "Run writes the working set";

    r.sim.Commit();
    EXPECT_FALSE(r.sim.IsStepInFlight());
    EXPECT_FALSE(SameFields(r.sim.Fields(), before));
}

TEST(HydrologyCaptureRunCommitLifecycle, CommitIsASwapWithNoAllocation)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig r(t);
    r.sim.Capture(NeutralLatch(r.params));
    r.sim.Run(r.in, r.ex);
    const float* working = &r.sim.WorkingFields().surfaceWater[0];
    const float* committed = &r.sim.Fields().surfaceWater[0];
    const float* workingVol = &r.sim.Basins().volume[0];
    r.sim.Commit();
    EXPECT_EQ(&r.sim.Fields().surfaceWater[0], working) << "Commit must swap the working array in";
    EXPECT_EQ(&r.sim.WorkingFields().surfaceWater[0], committed);
    EXPECT_NE(&r.sim.Basins().volume[0], workingVol);
}

TEST(HydrologyCaptureRunCommitLifecycle, WorkingFieldsValidBetweenCaptureAndCommit)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig r(t);
    r.sim.Capture(NeutralLatch(r.params));
    const float* p0 = &r.sim.WorkingFields().soilMoisture[0];
    EXPECT_EQ(r.sim.WorkingFields().CellCount(), r.sim.Fields().CellCount());
    EXPECT_TRUE(SameFields(r.sim.WorkingFields(), r.sim.Fields())) << "Capture: working := committed";
    r.sim.Run(r.in, r.ex);
    EXPECT_EQ(&r.sim.WorkingFields().soilMoisture[0], p0) << "no reallocation between Capture and Commit";
}

TEST(HydrologyCaptureRunCommitLifecycle, CommittedWeekIsOwnerSetAndSurvivesCommit)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig r(t);
    EXPECT_EQ(r.sim.CommittedWeek(), 0u);
    r.sim.SetCommittedWeek(7000000000ull);
    r.sim.Step(r.params, r.in, r.ex);
    EXPECT_EQ(r.sim.CommittedWeek(), 7000000000ull);
}

TEST(HydrologyCaptureRunCommitLatch, BiomeEditInvisibleBeforeCommitAndVisibleAfter)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig r(t);
    uint32_t cell = 0; BiomeIndex nb = 0;
    ASSERT_TRUE(PickEdit(r, cell, nb));
    const BiomeIndex old = r.sim.Terrain().biome[cell];
    const HydrologyFields before = r.sim.Fields();

    HydrologyLatch latch = NeutralLatch(r.params);
    BiomeEdit e; e.cell = cell; e.biome = nb;
    latch.biomeEdits.Add(e);
    r.sim.Capture(latch);
    EXPECT_EQ(r.sim.Terrain().biome[cell], old) << "committed biome unchanged after Capture";
    EXPECT_TRUE(SameFields(r.sim.Fields(), before));
    r.sim.Run(r.in, r.ex);
    EXPECT_EQ(r.sim.Terrain().biome[cell], old) << "committed biome unchanged after Run";
    EXPECT_TRUE(SameFields(r.sim.Fields(), before));
    r.sim.Commit();
    EXPECT_EQ(r.sim.Terrain().biome[cell], nb);
}

TEST(HydrologyCaptureRunCommitLatch, EditsAreAppliedInOrderAndInvalidOnesSkipped)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig r(t);
    uint32_t cell = 0; BiomeIndex nb = 0;
    ASSERT_TRUE(PickEdit(r, cell, nb));
    const BiomeIndex old = r.sim.Terrain().biome[cell];
    HydrologyLatch latch = NeutralLatch(r.params);
    BiomeEdit bad; bad.cell = 0xFFFFFFF0u; bad.biome = nb; latch.biomeEdits.Add(bad);
    BiomeEdit none; none.cell = cell; none.biome = kNoBiome; latch.biomeEdits.Add(none);
    BiomeEdit first; first.cell = cell; first.biome = old; latch.biomeEdits.Add(first);
    BiomeEdit last; last.cell = cell; last.biome = nb; latch.biomeEdits.Add(last);
    r.sim.Capture(latch);
    r.sim.Run(r.in, r.ex);
    r.sim.Commit();
    EXPECT_EQ(r.sim.Terrain().biome[cell], nb) << "later edit wins";
}

TEST(HydrologyCaptureRunCommitLatch, DiscardedCaptureDoesNotLeakEditsIntoNextStep)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig a(t), b(t);
    uint32_t cell = 0; BiomeIndex nb = 0;
    ASSERT_TRUE(PickEdit(b, cell, nb));
    HydrologyLatch latch = NeutralLatch(b.params);
    BiomeEdit e; e.cell = cell; e.biome = nb; latch.biomeEdits.Add(e);
    b.sim.Capture(latch);          // never committed
    b.sim.Capture(NeutralLatch(b.params));
    b.sim.Run(b.in, b.ex);
    b.sim.Commit();
    a.sim.Step(a.params, a.in, a.ex);
    EXPECT_TRUE(SameFields(a.sim.Fields(), b.sim.Fields()));
    EXPECT_EQ(b.sim.Terrain().biome[cell], t.biome[cell]);
}
