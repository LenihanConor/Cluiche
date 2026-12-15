// Hydrology save plan row 3: HydrologySimulation::RestoreCommitted / RestoreCompleted.
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace T = Draoi::HexWorld::Testing;
    using Biomes = Dia::Core::Containers::DynamicArray<BiomeIndex>;

    Biomes CopyBiomes(const Biomes& src)
    {
        Biomes out;
        out.Reserve(src.Size() + 8);
        for (uint32_t i = 0; i < src.Size(); ++i) out.Add(src[i]);
        return out;
    }

    struct Rig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        Dia::ParallelExecutor::SerialExecutor ex;
        std::vector<float> water, temp;
        WaterInput in;
        uint32_t n;

        Rig(const HydrologyTerrain& t, bool init = true)
        {
            n = static_cast<uint32_t>(t.width) * t.height;
            if (init)
            {
                const bool ok = sim.Initialise(t, params, T::ShippedBiomeRegistry(), err);
                EXPECT_TRUE(ok) << err.AsCStr();
            }
            water.assign(n, 0.7f);
            temp.assign(n, 0.6f);
            in.waterToGround = water.data();
            in.temperature = temp.data();
        }
        void StepWeek(uint32_t w) { in.week = static_cast<uint8_t>(w % 52); sim.Step(params, in, ex); }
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

    // Zeroes the derived arrays so a test proves the restore re-derives them.
    void ClearDerived(HydrologyFields& f, BasinState& b)
    {
        for (uint32_t i = 0; i < f.openWater.Size(); ++i) { f.openWater[i] = 0.0f; f.passability[i] = 0; }
        for (uint32_t i = 0; i < b.level.Size(); ++i) b.level[i] = 0.0f;
    }

    // Changes a stored value in every saved array so a restore is distinguishable from the current state.
    void Perturb(HydrologyFields& f, BasinState& b)
    {
        for (uint32_t i = 0; i < f.surfaceWater.Size(); ++i)
        {
            f.soilMoisture[i] += 0.25f; f.groundWater[i] += 0.5f; f.riverStore[i] += 0.125f;
            f.inundatedWeeks[i] = static_cast<uint16_t>(i % 7);
        }
        for (uint32_t i = 0; i < b.volume.Size(); ++i) { b.volume[i] *= 0.5f; b.iceFraction[i] = 0.25f; }
    }
}

TEST(HydrologyRestore, RestoreCommittedReadsBackTheInput)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig a(t), b(t);
    for (uint32_t w = 0; w < 3; ++w) a.StepWeek(w);
    HydrologyFields f = a.sim.Fields();
    BasinState bs = a.sim.Basins();
    Perturb(f, bs);
    Biomes biomes = CopyBiomes(a.sim.Terrain().biome);
    biomes[1] = a.sim.Terrain().biome[2];

    ASSERT_TRUE(b.sim.RestoreCommitted(4242u, f, bs, biomes));
    EXPECT_EQ(b.sim.CommittedWeek(), 4242u);
    EXPECT_TRUE(SameArray(b.sim.Terrain().biome, biomes));
    // Stored (saved) arrays equal the input; derived ones are re-derived.
    EXPECT_TRUE(SameArray(b.sim.Fields().surfaceWater, f.surfaceWater));
    EXPECT_TRUE(SameArray(b.sim.Fields().soilMoisture, f.soilMoisture));
    EXPECT_TRUE(SameArray(b.sim.Fields().groundWater, f.groundWater));
    EXPECT_TRUE(SameArray(b.sim.Fields().riverStore, f.riverStore));
    EXPECT_TRUE(SameArray(b.sim.Fields().riverFlow, f.riverFlow));
    EXPECT_TRUE(SameArray(b.sim.Fields().meanFlow, f.meanFlow));
    EXPECT_TRUE(SameArray(b.sim.Fields().ice, f.ice));
    EXPECT_TRUE(SameArray(b.sim.Fields().glacier, f.glacier));
    EXPECT_TRUE(SameArray(b.sim.Fields().inundatedWeeks, f.inundatedWeeks));
    EXPECT_TRUE(SameArray(b.sim.Fields().exposedWeeks, f.exposedWeeks));
    EXPECT_TRUE(SameArray(b.sim.Fields().snowYears, f.snowYears));
    EXPECT_TRUE(SameArray(b.sim.Fields().lowFlowWeeks, f.lowFlowWeeks));
    EXPECT_TRUE(SameArray(b.sim.Fields().glacierWeeks, f.glacierWeeks));
    EXPECT_TRUE(SameArray(b.sim.Fields().glacierFreeWeeks, f.glacierFreeWeeks));
    EXPECT_TRUE(SameArray(b.sim.Fields().glacierEligible, f.glacierEligible));
    EXPECT_TRUE(SameArray(b.sim.Fields().flooded, f.flooded));
    EXPECT_TRUE(SameArray(b.sim.Basins().volume, bs.volume));
    EXPECT_TRUE(SameArray(b.sim.Basins().iceFraction, bs.iceFraction));
}

TEST(HydrologyRestore, RestoreCompletedFillsTheWorkingSet)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig a(t), b(t);
    for (uint32_t w = 0; w < 3; ++w) a.StepWeek(w);
    HydrologyFields f = a.sim.Fields();
    BasinState bs = a.sim.Basins();
    Perturb(f, bs);
    WaterTotals totals = a.sim.LastTotals();
    totals.storage += 123.0;

    const HydrologyFields committedBefore = b.sim.Fields();
    ASSERT_TRUE(b.sim.RestoreCompleted(f, bs, totals));
    EXPECT_TRUE(SameArray(b.sim.WorkingFields().soilMoisture, f.soilMoisture));
    EXPECT_TRUE(SameArray(b.sim.WorkingFields().surfaceWater, f.surfaceWater));
    EXPECT_TRUE(SameArray(b.sim.WorkingFields().inundatedWeeks, f.inundatedWeeks));
    EXPECT_EQ(std::memcmp(&b.sim.GetWorkingTotals().storage, &totals.storage, sizeof(double)), 0);
    EXPECT_EQ(b.sim.GetWorkingBasins().Size(), b.sim.WorkingBasins().Size());
    EXPECT_TRUE(SameFields(b.sim.Fields(), committedBefore)) << "committed set untouched until Commit";
}

TEST(HydrologyRestore, MismatchedSizesReturnFalseAndChangeNothing)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig r(t);
    r.StepWeek(0);
    const HydrologyFields cf = r.sim.Fields();
    const BasinState cb = r.sim.Basins();
    const Biomes cbio = CopyBiomes(r.sim.Terrain().biome);
    r.sim.SetCommittedWeek(77);

    const HydrologyFields good = r.sim.Fields();
    const BasinState goodB = r.sim.Basins();
    const WaterTotals totals;

    auto expectUnchanged = [&](const char* what)
    {
        EXPECT_TRUE(SameFields(r.sim.Fields(), cf)) << what;
        EXPECT_TRUE(SameBasins(r.sim.Basins(), cb)) << what;
        EXPECT_TRUE(SameArray(r.sim.Terrain().biome, cbio)) << what;
        EXPECT_EQ(r.sim.CommittedWeek(), 77u) << what;
        EXPECT_FALSE(r.sim.IsStepInFlight()) << what;
    };

#define SHORTEN_FIELD(member)                                                                         \
    {                                                                                                 \
        HydrologyFields bad = good; bad.member.RemoveAt(bad.member.Size() - 1);                       \
        EXPECT_FALSE(r.sim.RestoreCommitted(5, bad, goodB, cbio)) << #member;                         \
        expectUnchanged("committed " #member);                                                        \
        EXPECT_FALSE(r.sim.RestoreCompleted(bad, goodB, totals)) << #member;                          \
        expectUnchanged("completed " #member);                                                        \
    }
    SHORTEN_FIELD(surfaceWater) SHORTEN_FIELD(soilMoisture) SHORTEN_FIELD(groundWater) SHORTEN_FIELD(riverStore)
    SHORTEN_FIELD(riverFlow) SHORTEN_FIELD(meanFlow) SHORTEN_FIELD(ice) SHORTEN_FIELD(glacier)
    SHORTEN_FIELD(openWater) SHORTEN_FIELD(inundatedWeeks) SHORTEN_FIELD(exposedWeeks) SHORTEN_FIELD(snowYears)
    SHORTEN_FIELD(lowFlowWeeks) SHORTEN_FIELD(glacierWeeks) SHORTEN_FIELD(glacierFreeWeeks)
    SHORTEN_FIELD(glacierEligible) SHORTEN_FIELD(flooded) SHORTEN_FIELD(passability)
#undef SHORTEN_FIELD

#define SHORTEN_BASIN(member)                                                                         \
    {                                                                                                 \
        BasinState bad = goodB; bad.member.RemoveAt(bad.member.Size() - 1);                           \
        EXPECT_FALSE(r.sim.RestoreCommitted(5, good, bad, cbio)) << #member;                          \
        expectUnchanged("committed basin " #member);                                                  \
        EXPECT_FALSE(r.sim.RestoreCompleted(good, bad, totals)) << #member;                           \
        expectUnchanged("completed basin " #member);                                                  \
    }
    SHORTEN_BASIN(volume) SHORTEN_BASIN(iceFraction) SHORTEN_BASIN(level)
#undef SHORTEN_BASIN

    Biomes shortBio = CopyBiomes(cbio);
    shortBio.RemoveAt(shortBio.Size() - 1);
    EXPECT_FALSE(r.sim.RestoreCommitted(5, good, goodB, shortBio));
    expectUnchanged("biome length");

    Biomes longBio = CopyBiomes(cbio);
    longBio.Add(cbio[0]);
    EXPECT_FALSE(r.sim.RestoreCommitted(5, good, goodB, longBio));
    expectUnchanged("biome length (long)");
}

TEST(HydrologyRestore, CallBeforeInitialiseReturnsFalse)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig donor(t);
    donor.StepWeek(0);
    Rig r(t, false);
    ASSERT_FALSE(r.sim.IsInitialised());
    EXPECT_FALSE(r.sim.RestoreCommitted(9, donor.sim.Fields(), donor.sim.Basins(), donor.sim.Terrain().biome));
    EXPECT_FALSE(r.sim.RestoreCompleted(donor.sim.Fields(), donor.sim.Basins(), WaterTotals()));
    EXPECT_EQ(r.sim.CommittedWeek(), 0u);
    EXPECT_FALSE(r.sim.IsStepInFlight());
}

TEST(HydrologyRestore, DerivedFieldsMatchInitialiseDerivation)
{
    for (int lakesOnly = 0; lakesOnly < 2; ++lakesOnly)
    {
        const HydrologyTerrain t = lakesOnly ? MakeLakesOnlyWorld() : MakeTwoLakesDryBasinRiver();
        Rig a(t), b(t);
        ASSERT_TRUE(a.sim.IsInitialised());
        // a's Initialise derivation is the reference: restore its own stores with derived arrays wiped.
        HydrologyFields f = a.sim.Fields();
        BasinState bs = a.sim.Basins();
        ClearDerived(f, bs);
        ASSERT_TRUE(b.sim.RestoreCommitted(0, f, bs, a.sim.Terrain().biome)) << lakesOnly;
        EXPECT_TRUE(SameFields(b.sim.Fields(), a.sim.Fields())) << lakesOnly;
        EXPECT_TRUE(SameBasins(b.sim.Basins(), a.sim.Basins())) << lakesOnly;
        EXPECT_TRUE(SameArray(b.sim.Inundated(), a.sim.Inundated())) << lakesOnly;

        // Same for the working set via RestoreCompleted + Commit.
        Rig c(t);
        ASSERT_TRUE(c.sim.RestoreCompleted(f, bs, WaterTotals()));
        EXPECT_TRUE(SameFields(c.sim.WorkingFields(), a.sim.Fields())) << lakesOnly;
    }
}

TEST(HydrologyRestore, RestoreCompletedThenCommitMakesItCommitted)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig a(t), b(t);
    for (uint32_t w = 0; w < 3; ++w) a.StepWeek(w);
    HydrologyFields f = a.sim.Fields();
    BasinState bs = a.sim.Basins();
    Perturb(f, bs);

    ASSERT_TRUE(b.sim.RestoreCompleted(f, bs, a.sim.LastTotals()));
    b.sim.Commit();
    EXPECT_FALSE(b.sim.IsStepInFlight());
    EXPECT_TRUE(SameArray(b.sim.Fields().soilMoisture, f.soilMoisture));
    EXPECT_TRUE(SameArray(b.sim.Fields().surfaceWater, f.surfaceWater));
    EXPECT_TRUE(SameArray(b.sim.Basins().volume, bs.volume));
    EXPECT_TRUE(SameArray(b.sim.Basins().iceFraction, bs.iceFraction));
    EXPECT_TRUE(SameArray(b.sim.Terrain().biome, a.sim.Terrain().biome));
}

TEST(HydrologyRestore, ResumedRunIsBitIdentical)
{
    for (uint32_t followSteps : { 1u, 13u })
    {
        const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
        Rig a(t), b(t);
        a.StepWeek(0);
        const HydrologyFields f = a.sim.Fields();
        const BasinState bs = a.sim.Basins();
        const Biomes bio = CopyBiomes(a.sim.Terrain().biome);
        ASSERT_TRUE(b.sim.RestoreCommitted(1, f, bs, bio));
        for (uint32_t w = 1; w <= followSteps; ++w)
        {
            a.StepWeek(w);
            b.StepWeek(w);
            ASSERT_TRUE(SameFields(a.sim.Fields(), b.sim.Fields())) << "follow " << followSteps << " week " << w;
            ASSERT_TRUE(SameBasins(a.sim.Basins(), b.sim.Basins())) << "follow " << followSteps << " week " << w;
        }
    }
}

TEST(HydrologyRestore, RestoreDoesNotReallocateBuffers)
{
    // No allocation-counting utility exists in the Draoi tests; assert buffer addresses are stable instead.
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig a(t), b(t);
    a.StepWeek(0);
    const float* committed = &b.sim.Fields().soilMoisture[0];
    const float* working = &b.sim.WorkingFields().soilMoisture[0];
    const float* vol = &b.sim.Basins().volume[0];
    const BiomeIndex* bio = &b.sim.Terrain().biome[0];
    ASSERT_TRUE(b.sim.RestoreCommitted(1, a.sim.Fields(), a.sim.Basins(), a.sim.Terrain().biome));
    ASSERT_TRUE(b.sim.RestoreCompleted(a.sim.Fields(), a.sim.Basins(), WaterTotals()));
    EXPECT_EQ(&b.sim.Fields().soilMoisture[0], committed);
    EXPECT_EQ(&b.sim.WorkingFields().soilMoisture[0], working);
    EXPECT_EQ(&b.sim.Basins().volume[0], vol);
    EXPECT_EQ(&b.sim.Terrain().biome[0], bio);
}

TEST(HydrologyRestore, RestoredBiomeDrivesTheNextStepNotTheWorldBiome)
{
    const BiomeIndex grass = T::ShippedBiomeRegistry().Find(Dia::Core::StringCRC("Biome.Grassland"));
    const BiomeIndex wetland = T::ShippedBiomeRegistry().Find(Dia::Core::StringCRC("Biome.Wetland"));
    ASSERT_NE(grass, wetland);
    HydrologyTerrain grassWorld = MakeTwoLakesDryBasinRiver();   // the grids start every cell on one biome; make it Grassland
    HydrologyTerrain wetWorld = MakeTwoLakesDryBasinRiver();
    for (uint32_t i = 0; i < wetWorld.biome.Size(); ++i) { grassWorld.biome[i] = grass; wetWorld.biome[i] = wetland; }

    Rig a(wetWorld);          // built Wetland: the uninterrupted run
    Rig b(grassWorld);        // built Grassland (what World Generation says), then restored over
    Rig control(grassWorld);  // Grassland throughout
    a.StepWeek(0);
    control.StepWeek(0);
    ASSERT_TRUE(b.sim.RestoreCommitted(1, a.sim.Fields(), a.sim.Basins(), CopyBiomes(a.sim.Terrain().biome)));
    for (uint32_t w = 1; w <= 13; ++w)
    {
        a.StepWeek(w);
        b.StepWeek(w);
        control.StepWeek(w);
    }
    EXPECT_TRUE(SameFields(a.sim.Fields(), b.sim.Fields())) << "the restored biome's capacities drive the step";
    EXPECT_TRUE(SameBasins(a.sim.Basins(), b.sim.Basins()));
    EXPECT_FALSE(SameFields(control.sim.Fields(), b.sim.Fields())) << "control: Grassland capacities would differ";
}

// ---- Hydrology save, plan task 21: edge cases of the restore surface (1-cell, empty basin set, week bounds, float limits) ----
namespace
{
    // A flat all-land world of the given size (the grids' biome 0 is not land, so stores would not hold water).
    HydrologyTerrain LandWorld(uint32_t width, uint32_t height)
    {
        HydrologyTerrain t = TestGridDetail::BlankSized(width, height);
        const BiomeIndex grass = T::ShippedBiomeRegistry().Find(Dia::Core::StringCRC("Biome.Grassland"));
        for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = grass;
        return t;
    }

    // Saves `a` after `savedWeeks`, restores it into a fresh `b` at `restoredWeek`, then steps both `follow` weeks: equal at every step.
    void ExpectRestoreResumesBitIdentical(const HydrologyTerrain& t, uint32_t savedWeeks, uint32_t follow, uint64_t restoredWeek)
    {
        Rig a(t), b(t), fresh(t);
        for (uint32_t w = 0; w < savedWeeks; ++w) a.StepWeek(w);
        ASSERT_FALSE(SameFields(a.sim.Fields(), fresh.sim.Fields())) << "control: stepping changed the state, so the restore has something to carry";
        ASSERT_TRUE(b.sim.RestoreCommitted(restoredWeek, a.sim.Fields(), a.sim.Basins(), CopyBiomes(a.sim.Terrain().biome)));
        EXPECT_EQ(restoredWeek, b.sim.CommittedWeek());
        EXPECT_TRUE(SameFields(a.sim.Fields(), b.sim.Fields())) << "restored state";
        EXPECT_TRUE(SameBasins(a.sim.Basins(), b.sim.Basins()));
        for (uint32_t w = savedWeeks; w < savedWeeks + follow; ++w)
        {
            a.StepWeek(w);
            b.StepWeek(w);
            ASSERT_TRUE(SameFields(a.sim.Fields(), b.sim.Fields())) << "week " << w;
            ASSERT_TRUE(SameBasins(a.sim.Basins(), b.sim.Basins())) << "week " << w;
        }
    }

    // Visits every saved float array (cell stores then basin stores).
    template <class F>
    void ForEachFloatStore(HydrologyFields& f, BasinState& b, F&& fn)
    {
        fn("surface_water", f.surfaceWater); fn("soil_moisture", f.soilMoisture); fn("ground_water", f.groundWater);
        fn("river_store", f.riverStore);     fn("river_flow", f.riverFlow);       fn("mean_flow", f.meanFlow);
        fn("ice", f.ice);                    fn("glacier", f.glacier);
        fn("volume", b.volume);              fn("ice_fraction", b.iceFraction);
    }

    uint32_t FloatBits(float v) { uint32_t u; std::memcpy(&u, &v, sizeof(u)); return u; }
}

TEST(HydrologyRestoreEdges, OneCellWorldRestoresAndResumesBitIdentical)
{
    const HydrologyTerrain t = LandWorld(1, 1);
    Rig probe(t);
    ASSERT_EQ(1u, probe.sim.Fields().CellCount());
    ASSERT_EQ(0u, probe.sim.Basins().volume.Size());
    ASSERT_GT(probe.sim.Fields().soilMoisture[0], 0.0f) << "the one cell holds real water";
    ExpectRestoreResumesBitIdentical(t, 3, 13, 3);
}

TEST(HydrologyRestoreEdges, TwoCellWorldsRestoreAndResumeBitIdentical)
{
    for (uint32_t wide = 0; wide < 2; ++wide)
    {
        SCOPED_TRACE(wide ? "2x1" : "1x2");
        const HydrologyTerrain t = wide ? LandWorld(2, 1) : LandWorld(1, 2);
        Rig probe(t);
        ASSERT_EQ(2u, probe.sim.Fields().CellCount());
        ExpectRestoreResumesBitIdentical(t, 3, 13, 3);
    }
}

TEST(HydrologyRestoreEdges, ABasinFreeLakesOnlyWorldRestoresWithEmptyBasinArrays)
{
    HydrologyTerrain t = LandWorld(8, 8);
    t.basinsFromLakesOnly = true;   // lakes-only with no lake: zero working basins, nothing to save per basin
    Rig a(t), b(t);
    ASSERT_EQ(0u, a.sim.Basins().volume.Size());
    for (uint32_t w = 0; w < 3; ++w) a.StepWeek(w);
    ExpectRestoreResumesBitIdentical(t, 3, 13, 3);

    // The working set restores through the same empty basin arrays, and a one-basin array no longer fits.
    ASSERT_TRUE(b.sim.RestoreCompleted(a.sim.Fields(), a.sim.Basins(), a.sim.LastTotals()));
    EXPECT_TRUE(SameFields(b.sim.WorkingFields(), a.sim.Fields()));
    EXPECT_EQ(0u, b.sim.GetWorkingBasins().Size());
    BasinState oneBasin = a.sim.Basins();
    oneBasin.Resize(1);
    const HydrologyFields before = b.sim.Fields();
    EXPECT_FALSE(b.sim.RestoreCommitted(9, a.sim.Fields(), oneBasin, CopyBiomes(a.sim.Terrain().biome)));
    EXPECT_TRUE(SameFields(before, b.sim.Fields())) << "a refused restore changes nothing";
}

TEST(HydrologyRestoreEdges, AWorldWhoseOnlyBasinIsADroppedTinyDepressionHasZeroWorkingBasins)
{
    HydrologyTerrain t = LandWorld(10, 8);
    const float beds[2] = { 9.0f - 0.015625f, 9.0f - 0.015625f };   // capacity 0.625, below the minimum: dropped
    TestGridDetail::AddColumnBasin(t, 1, 1, 2, beds, 9.0f, false);
    ASSERT_EQ(1u, t.basins.Size());
    Rig a(t);
    ASSERT_EQ(0u, a.sim.Basins().volume.Size()) << "the terrain's basin is not a working basin";
    ExpectRestoreResumesBitIdentical(t, 3, 13, 3);
}

TEST(HydrologyRestoreEdges, WeekZeroAndAHugeWeekRestoreExactlyAndDoNotChangeTheSteps)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    const uint64_t weeks[] = { 0ull, 1ull, 306783377ull, 0xFFFFFFFFull, 0xFFFFFFFFFFFFFFFFull };
    Rig reference(t);
    for (uint32_t w = 0; w < 3; ++w) reference.StepWeek(w);
    Rig control(t);
    for (uint32_t w = 0; w < 3; ++w) control.StepWeek(w);
    for (uint32_t w = 3; w < 16; ++w) control.StepWeek(w);
    for (uint64_t week : weeks)
    {
        SCOPED_TRACE(week);
        Rig b(t);
        ASSERT_TRUE(b.sim.RestoreCommitted(week, reference.sim.Fields(), reference.sim.Basins(), CopyBiomes(reference.sim.Terrain().biome)));
        EXPECT_EQ(week, b.sim.CommittedWeek());
        EXPECT_TRUE(SameFields(reference.sim.Fields(), b.sim.Fields()));
        for (uint32_t w = 3; w < 16; ++w) b.StepWeek(w);
        EXPECT_TRUE(SameFields(control.sim.Fields(), b.sim.Fields())) << "the restored week number does not enter the step";
        EXPECT_TRUE(SameBasins(control.sim.Basins(), b.sim.Basins()));
    }
}

TEST(HydrologyRestoreEdges, DenormalsAreBitExactInEveryFloatStoreAndMinusZeroBehavesAsZero)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    const float denormals[] = { 1.0e-45f, 1.17549421e-38f, 2.0e-40f, 5.9e-39f };
    Rig donor(t), denorm(t), plus(t), minus(t);
    HydrologyFields fd = donor.sim.Fields();
    BasinState bd = donor.sim.Basins();
    HydrologyFields fp = fd, fm = fd;
    BasinState bp = bd, bm = bd;
    ForEachFloatStore(fd, bd, [&](const char*, Dia::Core::Containers::DynamicArray<float>& a) {
        for (uint32_t i = 0; i < a.Size(); ++i) a[i] = denormals[i % 4];
    });
    ForEachFloatStore(fp, bp, [&](const char*, Dia::Core::Containers::DynamicArray<float>& a) {
        for (uint32_t i = 0; i < a.Size(); ++i) a[i] = 0.0f;
    });
    ForEachFloatStore(fm, bm, [&](const char*, Dia::Core::Containers::DynamicArray<float>& a) {
        for (uint32_t i = 0; i < a.Size(); ++i) a[i] = -0.0f;
    });
    // iceFraction is a fraction: denormal is inside [0,1]; all three sets are legal stores.
    ASSERT_TRUE(denorm.sim.RestoreCommitted(5, fd, bd, CopyBiomes(donor.sim.Terrain().biome)));
    ASSERT_TRUE(plus.sim.RestoreCommitted(5, fp, bp, CopyBiomes(donor.sim.Terrain().biome)));
    ASSERT_TRUE(minus.sim.RestoreCommitted(5, fm, bm, CopyBiomes(donor.sim.Terrain().biome)));

    HydrologyFields rd = denorm.sim.Fields();
    BasinState rbd = denorm.sim.Basins();
    uint32_t arrays = 0;
    ForEachFloatStore(rd, rbd, [&](const char* name, Dia::Core::Containers::DynamicArray<float>& got) {
        ++arrays;
        const Dia::Core::Containers::DynamicArray<float>& want =
            std::string(name) == "volume" ? bd.volume : std::string(name) == "ice_fraction" ? bd.iceFraction
            : std::string(name) == "surface_water" ? fd.surfaceWater : std::string(name) == "soil_moisture" ? fd.soilMoisture
            : std::string(name) == "ground_water" ? fd.groundWater : std::string(name) == "river_store" ? fd.riverStore
            : std::string(name) == "river_flow" ? fd.riverFlow : std::string(name) == "mean_flow" ? fd.meanFlow
            : std::string(name) == "ice" ? fd.ice : fd.glacier;
        ASSERT_EQ(want.Size(), got.Size()) << name;
        for (uint32_t i = 0; i < got.Size(); ++i) ASSERT_EQ(FloatBits(want[i]), FloatBits(got[i])) << name << "[" << i << "]";
    });
    EXPECT_EQ(10u, arrays);

    // -0.0 and +0.0 stores are the same state to the simulation: every following step matches numerically (float ==).
    for (uint32_t w = 0; w < 4; ++w)
    {
        denorm.StepWeek(w); plus.StepWeek(w); minus.StepWeek(w);
        HydrologyFields pf = plus.sim.Fields(), mf = minus.sim.Fields(), df = denorm.sim.Fields();
        ForEachFloatStore(pf, bp, [&](const char* name, Dia::Core::Containers::DynamicArray<float>& pa) {
            const Dia::Core::Containers::DynamicArray<float>& ma =
                std::string(name) == "surface_water" ? mf.surfaceWater : std::string(name) == "soil_moisture" ? mf.soilMoisture
                : std::string(name) == "ground_water" ? mf.groundWater : std::string(name) == "river_store" ? mf.riverStore
                : std::string(name) == "river_flow" ? mf.riverFlow : std::string(name) == "mean_flow" ? mf.meanFlow
                : std::string(name) == "ice" ? mf.ice : std::string(name) == "glacier" ? mf.glacier : pa;
            for (uint32_t i = 0; i < pa.Size(); ++i) ASSERT_EQ(pa[i], ma[i]) << name << "[" << i << "] week " << w;
        });
        for (uint32_t i = 0; i < df.soilMoisture.Size(); ++i)
        {
            ASSERT_TRUE(std::isfinite(df.soilMoisture[i]) && std::isfinite(df.groundWater[i]) && std::isfinite(df.surfaceWater[i])) << i;
            ASSERT_GE(df.soilMoisture[i], 0.0f) << i;
        }
        for (uint32_t i = 0; i < minus.sim.Basins().volume.Size(); ++i) ASSERT_EQ(plus.sim.Basins().volume[i], minus.sim.Basins().volume[i]);
    }
}
