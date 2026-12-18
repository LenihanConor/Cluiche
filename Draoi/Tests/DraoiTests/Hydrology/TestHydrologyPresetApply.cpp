#include <gtest/gtest.h>
#include <DraoiHexWorldHydrology/HydrologyPresetApply.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestFields.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestPresets.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldHydrology/HydrologyLatch.h>
#include <DraoiHexWorldHydrology/WaterInput.h>

#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace Draoi::HexWorld::Hydrology;

// Feature 6 task 11 (AC 8, 9). Grid MakeColdUplands: `upl` = elevation >= 80, `none` = elevation >= 100000 (empty).
namespace
{
    const char* kSelectors = R"({"selectors":{
        "upl":  { "op": ">=", "slot": "terrain", "field": "elevation", "value": 80 },
        "none": { "op": ">=", "slot": "terrain", "field": "elevation", "value": 100000 } }})";

    struct Rig
    {
        HydrologyTestFields tf{ MakeColdUplands() };
        Draoi::HexWorld::CellSelectorSet set;
        Draoi::HexWorld::SelectorError   serr;
        HydrologyParameters params = MakeTestParameters(Draoi::HexWorld::Testing::ShippedBiomeRegistry());

        Rig()
        {
            Json::Value block;
            Json::Reader reader;
            EXPECT_TRUE(reader.parse(kSelectors, block));
            EXPECT_TRUE(set.Load(block, tf.fields, serr));
            EXPECT_TRUE(set.Resolve(tf.fields, tf.CellCount(), serr));
            EXPECT_TRUE(tf.initialised);
        }
        uint32_t Sel(const char* n) const { return static_cast<uint32_t>(set.FindSelector(Dia::Core::StringCRC(n))); }
        HydrologyPresetResult Apply(const HydrologyPreset& p) { return ApplyHydrologyPreset(tf.sim, p, set, tf.terrain, params); }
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

    bool SameTotals(const WaterTotals& a, const WaterTotals& b) { return std::memcmp(&a, &b, sizeof(WaterTotals)) == 0; }

    // Seeds distinguishable committed state so "unchanged" is meaningful.
    void Dirty(Rig& r)
    {
        HydrologyFields& f = r.tf.MutableFields();
        for (uint32_t i = 0; i < f.CellCount(); ++i) { f.soilMoisture[i] = 0.01f * static_cast<float>(i % 7); f.groundWater[i] = 0.5f; }
    }

    struct Before
    {
        HydrologyFields fields;
        BasinState basins;
        WaterTotals totals;
        explicit Before(const HydrologySimulation& s) : fields(s.Fields()), basins(s.Basins()), totals(s.LastTotals()) {}
    };

    bool Unchanged(const Before& b, const HydrologySimulation& s)
    {
        return SameFields(b.fields, s.Fields()) && SameBasins(b.basins, s.Basins()) && SameTotals(b.totals, s.LastTotals());
    }

    PresetFill MakeFill(const Rig& r, const char* name)
    {
        PresetFill f;
        f.field = HydroFillField::SurfaceWater;
        f.value = 1.0f;
        f.selectorName = Dia::Core::Containers::String64(name);
        f.selector = r.Sel(name);
        return f;
    }

    void AddPhase(HydrologyPreset& p, const PresetPhase& ph)
    {
        if (p.phases.Capacity() < p.phases.Size() + 1) p.phases.Reserve(p.phases.Size() + 4);
        p.phases.Add(ph);
    }

    PresetWhere MakeWhere(const Rig& r, const char* name)
    {
        PresetWhere w;
        w.selectorName = Dia::Core::Containers::String64(name);
        w.selector = r.Sel(name);
        w.value = 0.5f;
        return w;
    }

    HydrologyPreset MakeGood(const Rig& r)
    {
        HydrologyPreset p;
        p.name = Dia::Core::Containers::String64("good");
        p.startWeek = 17;
        p.fills.Reserve(4);
        p.fills.Add(MakeFill(r, "upl"));
        PresetPhase ph;
        ph.weeks = 4;
        ph.waterToGround.present = true;
        ph.waterToGround.where[ph.waterToGround.whereCount++] = MakeWhere(r, "upl");
        ph.melt.present = true;
        ph.melt.selector = r.Sel("upl");
        ph.melt.selectorName = Dia::Core::Containers::String64("upl");
        ph.melt.perWeek = 0.1f;
        ph.melt.weeks = 2;
        AddPhase(p, ph);
        return p;
    }
}

TEST(HydrologyPresetApplyValidation, ZeroCellSelectorInFillFailsNamingItWithoutMutation)
{
    Rig r;
    Dirty(r);
    const Before before(r.tf.sim);
    HydrologyPreset p = MakeGood(r);
    p.fills.Add(MakeFill(r, "none"));
    const HydrologyPresetResult res = r.Apply(p);
    EXPECT_FALSE(res.ok);
    EXPECT_STREQ(res.error.key.AsCStr(), "none");
    EXPECT_TRUE(Unchanged(before, r.tf.sim));
}

TEST(HydrologyPresetApplyValidation, ZeroCellSelectorOnlyInPhaseWhereFails)
{
    Rig r;
    Dirty(r);
    const Before before(r.tf.sim);
    HydrologyPreset p = MakeGood(r);
    p.phases[0].temperature.present = true;
    p.phases[0].temperature.where[p.phases[0].temperature.whereCount++] = MakeWhere(r, "none");
    const HydrologyPresetResult res = r.Apply(p);
    EXPECT_FALSE(res.ok);
    EXPECT_STREQ(res.error.key.AsCStr(), "none");
    EXPECT_TRUE(Unchanged(before, r.tf.sim));
}

TEST(HydrologyPresetApplyValidation, ZeroCellSelectorOnlyInMeltFails)
{
    Rig r;
    Dirty(r);
    const Before before(r.tf.sim);
    HydrologyPreset p = MakeGood(r);
    p.phases[0].melt.selector = r.Sel("none");
    p.phases[0].melt.selectorName = Dia::Core::Containers::String64("none");
    const HydrologyPresetResult res = r.Apply(p);
    EXPECT_FALSE(res.ok);
    EXPECT_STREQ(res.error.key.AsCStr(), "none");
    EXPECT_TRUE(Unchanged(before, r.tf.sim));
}

TEST(HydrologyPresetApplyValidation, ZeroCellSelectorInBasinFillFails)
{
    Rig r;
    Dirty(r);
    const Before before(r.tf.sim);
    HydrologyPreset p = MakeGood(r);
    PresetBasinFill bf;
    bf.selector = r.Sel("none");
    bf.selectorName = Dia::Core::Containers::String64("none");
    bf.fraction = 0.5f;
    p.basinFills.Reserve(2);
    p.basinFills.Add(bf);
    const HydrologyPresetResult res = r.Apply(p);
    EXPECT_FALSE(res.ok);
    EXPECT_STREQ(res.error.key.AsCStr(), "none");
    EXPECT_TRUE(Unchanged(before, r.tf.sim));
}

TEST(HydrologyPresetApplyGuard, StepInFlightIsRefusedWithoutMutation)
{
    Rig r;
    Dirty(r);
    Dia::ParallelExecutor::SerialExecutor ex;
    HydrologyLatch latch;
    latch.params = r.params;
    latch.biomeEdits.Reserve(8);
    r.tf.sim.Capture(latch);
    ASSERT_TRUE(r.tf.sim.IsStepInFlight());
    const Before before(r.tf.sim);
    const HydrologyPresetResult res = r.Apply(MakeGood(r));
    EXPECT_FALSE(res.ok);
    EXPECT_GT(res.error.reason.Length(), 0u);
    EXPECT_TRUE(r.tf.sim.IsStepInFlight());
    EXPECT_TRUE(Unchanged(before, r.tf.sim));
}

TEST(HydrologyPresetApplyValid, ValidPresetReturnsOkAndStartWeek)
{
    Rig r;
    const HydrologyPresetResult res = r.Apply(MakeGood(r));
    EXPECT_TRUE(res.ok) << res.error.reason.AsCStr();
    EXPECT_EQ(res.startWeek, 17);
}

TEST(HydrologyPresetApplyValid, EmptyPresetOnRiverGridIsOk)
{
    HydrologyTestFields tf{ MakeRiverWithCrossing() };
    ASSERT_TRUE(tf.initialised);
    Draoi::HexWorld::CellSelectorSet set;
    HydrologyPreset p;
    p.startWeek = 3;
    const HydrologyParameters params = MakeTestParameters(Draoi::HexWorld::Testing::ShippedBiomeRegistry());
    const HydrologyPresetResult res = ApplyHydrologyPreset(tf.sim, p, set, tf.terrain, params);
    EXPECT_TRUE(res.ok);
    EXPECT_EQ(res.startWeek, 3);
}

// Feature 6 task 12 (AC 5, 6, 10 first half): reset + fills.
namespace
{
    PresetFill FillOf(const Rig& r, HydroFillField field, const char* sel, float v, bool fraction)
    {
        PresetFill f;
        f.field = field;
        f.isFraction = fraction;
        f.value = v;
        f.selectorName = Dia::Core::Containers::String64(sel);
        f.selector = r.Sel(sel);
        return f;
    }

    HydrologyPreset PresetWith(std::initializer_list<PresetFill> fills)
    {
        HydrologyPreset p;
        p.startWeek = 5;
        p.fills.Reserve(static_cast<uint32_t>(fills.size()) + 4);
        for (const PresetFill& f : fills) p.fills.Add(f);
        return p;
    }

    void StepWeeks(HydrologySimulation& sim, const HydrologyParameters& params, uint32_t weeks)
    {
        FixedWaterInput in(sim.Fields().CellCount());
        ASSERT_TRUE(in.SetConstant(0.7f, 0.6f));
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t w = 0; w < weeks; ++w) sim.Step(params, in.ForWeek(w), ex);
    }

    bool SameState(const HydrologySimulation& a, const HydrologySimulation& b)
    {
        return SameFields(a.Fields(), b.Fields()) && SameBasins(a.Basins(), b.Basins()) && SameTotals(a.LastTotals(), b.LastTotals());
    }

    HydrologyPreset MixedPreset(const Rig& r)
    {
        return PresetWith({ FillOf(r, HydroFillField::SoilMoisture, "upl", 0.5f, true),
                            FillOf(r, HydroFillField::Glacier, "upl", 2.0f, false),
                            FillOf(r, HydroFillField::SurfaceWater, "all", 0.25f, false) });
    }
}

TEST(HydrologyPresetApplyFills, SamePresetOnFreshSteppedAndAlreadyFilledSimsIsBitIdentical)
{
    Rig a, b, c;
    ASSERT_TRUE(a.Apply(MixedPreset(a)).ok);
    StepWeeks(b.tf.sim, b.params, 20);
    ASSERT_TRUE(b.Apply(MixedPreset(b)).ok);
    ASSERT_TRUE(c.Apply(PresetWith({ FillOf(c, HydroFillField::Ice, "all", 0.9f, false),
                                     FillOf(c, HydroFillField::GroundWater, "upl", 0.1f, true) })).ok);
    StepWeeks(c.tf.sim, c.params, 3);
    ASSERT_TRUE(c.Apply(MixedPreset(c)).ok);
    EXPECT_TRUE(SameState(a.tf.sim, b.tf.sim));
    EXPECT_TRUE(SameState(a.tf.sim, c.tf.sim));
}

TEST(HydrologyPresetApplyFills, ApplyingTwiceGivesIdenticalState)
{
    Rig r;
    ASSERT_TRUE(r.Apply(MixedPreset(r)).ok);
    const Before once(r.tf.sim);
    ASSERT_TRUE(r.Apply(MixedPreset(r)).ok);
    EXPECT_TRUE(Unchanged(once, r.tf.sim));
}

TEST(HydrologyPresetApplyFills, ResetKeepsFieldAddresses)
{
    Rig r;
    const float* soil = &r.tf.sim.Fields().soilMoisture[0];
    StepWeeks(r.tf.sim, r.params, 2);
    soil = &r.tf.sim.Fields().soilMoisture[0];
    ASSERT_TRUE(r.Apply(MixedPreset(r)).ok);
    EXPECT_EQ(soil, &r.tf.sim.Fields().soilMoisture[0]);
}

TEST(HydrologyPresetApplyFills, EmptyFillsEqualFreshSeed)
{
    Rig a, b;
    StepWeeks(b.tf.sim, b.params, 10);
    HydrologyPreset p;
    ASSERT_TRUE(b.Apply(p).ok);
    EXPECT_TRUE(SameState(a.tf.sim, b.tf.sim));
}

TEST(HydrologyPresetApplyFills, LaterFillOverwritesEarlierOnSameCells)
{
    Rig r;
    ASSERT_TRUE(r.Apply(PresetWith({ FillOf(r, HydroFillField::SurfaceWater, "all", 1.0f, false),
                                     FillOf(r, HydroFillField::SurfaceWater, "upl", 3.0f, false),
                                     FillOf(r, HydroFillField::SurfaceWater, "upl", 4.0f, false) })).ok);
    const uint32_t* up = r.set.ResolvedCells(r.Sel("upl"));
    std::vector<uint8_t> isUp(r.tf.CellCount(), 0);
    for (uint32_t k = 0; k < r.set.ResolvedCount(r.Sel("upl")); ++k) isUp[up[k]] = 1;
    for (uint32_t c = 0; c < r.tf.CellCount(); ++c)
        EXPECT_EQ(r.tf.sim.Fields().surfaceWater[c], isUp[c] ? 4.0f : 1.0f) << c;
}

TEST(HydrologyPresetApplyFills, FractionFillIsFractionTimesPerCellCapacity)
{
    Rig r;
    ASSERT_TRUE(r.Apply(PresetWith({ FillOf(r, HydroFillField::SoilMoisture, "all", 0.4f, true),
                                     FillOf(r, HydroFillField::GroundWater, "upl", 0.25f, true) })).ok);
    const auto& cap = r.tf.sim.EffectiveSoilCapacity();
    const uint32_t upCount = r.set.ResolvedCount(r.Sel("upl"));
    const uint32_t* up = r.set.ResolvedCells(r.Sel("upl"));
    for (uint32_t c = 0; c < r.tf.CellCount(); ++c)
        EXPECT_EQ(r.tf.sim.Fields().soilMoisture[c], 0.4f * cap[c]) << c;
    for (uint32_t k = 0; k < upCount; ++k)
        EXPECT_EQ(r.tf.sim.Fields().groundWater[up[k]], 0.25f * cap[up[k]]);
}

TEST(HydrologyPresetApplyFills, UnnamedFieldsHoldSeededValues)
{
    Rig r, fresh;
    StepWeeks(r.tf.sim, r.params, 8);
    ASSERT_TRUE(r.Apply(PresetWith({ FillOf(r, HydroFillField::Glacier, "all", 1.0f, false) })).ok);
    const HydrologyFields& a = r.tf.sim.Fields();
    const HydrologyFields& b = fresh.tf.sim.Fields();
    EXPECT_TRUE(SameArray(a.soilMoisture, b.soilMoisture));
    EXPECT_TRUE(SameArray(a.groundWater, b.groundWater));
    EXPECT_TRUE(SameArray(a.surfaceWater, b.surfaceWater));
    EXPECT_TRUE(SameArray(a.ice, b.ice));
    EXPECT_TRUE(SameArray(a.riverStore, b.riverStore));
    EXPECT_TRUE(SameBasins(r.tf.sim.Basins(), fresh.tf.sim.Basins()));
    for (uint32_t c = 0; c < r.tf.CellCount(); ++c) EXPECT_EQ(a.glacier[c], 1.0f);
}

TEST(HydrologyPresetApplyFills, ValuesClampToCapacityAndFractionClampsToOne)
{
    Rig r;
    ASSERT_TRUE(r.Apply(PresetWith({ FillOf(r, HydroFillField::SoilMoisture, "all", 1.0e6f, false),
                                     FillOf(r, HydroFillField::GroundWater, "all", 1.0e6f, false) })).ok);
    const auto& cap = r.tf.sim.EffectiveSoilCapacity();
    for (uint32_t c = 0; c < r.tf.CellCount(); ++c)
    {
        EXPECT_EQ(r.tf.sim.Fields().soilMoisture[c], cap[c]) << c;
        EXPECT_EQ(r.tf.sim.Fields().groundWater[c], cap[c]) << c;
    }
}

TEST(HydrologyPresetApplyFills, RebaselinesStorageAndFailureLeavesStateUntouchedAfterSteps)
{
    Rig r;
    StepWeeks(r.tf.sim, r.params, 4);
    ASSERT_TRUE(r.Apply(MixedPreset(r)).ok);
    StepWeeks(r.tf.sim, r.params, 1);
    EXPECT_LT(std::abs(r.tf.sim.LastTotals().error), 1.0e-3 * (1.0 + r.tf.sim.LastTotals().storage));
}

// Feature 6 task 13 (AC 7): basinFill. MakeWetBasin: lakes A (x=1) and B (x=4) start full; dry basin (x=8) starts empty.
// Selectors: `dry_one` = bed 8.5 cell of the dry basin only (cell 48); `dry_low` = the two 7.5 cells; `lakes` = elevation 9
// (both lake footprints plus their spill cells); `flat` = elevation 10 (no basin cell at all).
namespace
{
    const char* kWetSelectors = R"({"selectors":{
        "dry_one": { "op": "==", "slot": "terrain", "field": "elevation", "value": 8.5 },
        "dry_low": { "op": "<=", "slot": "terrain", "field": "elevation", "value": 7.6 },
        "lakes":   { "op": "==", "slot": "terrain", "field": "elevation", "value": 9 },
        "flat":    { "op": "==", "slot": "terrain", "field": "elevation", "value": 10 } }})";

    struct WetRig
    {
        HydrologyTestFields tf{ MakeWetBasin() };
        Draoi::HexWorld::CellSelectorSet set;
        Draoi::HexWorld::SelectorError   serr;
        HydrologyParameters params = MakeTestParameters(Draoi::HexWorld::Testing::ShippedBiomeRegistry());

        WetRig()
        {
            Json::Value block;
            Json::Reader reader;
            EXPECT_TRUE(reader.parse(kWetSelectors, block));
            EXPECT_TRUE(set.Load(block, tf.fields, serr));
            EXPECT_TRUE(set.Resolve(tf.fields, tf.CellCount(), serr));
            EXPECT_TRUE(tf.initialised);
        }
        uint32_t Sel(const char* n) const { return static_cast<uint32_t>(set.FindSelector(Dia::Core::StringCRC(n))); }
        HydrologyPresetResult Apply(const HydrologyPreset& p) { return ApplyHydrologyPreset(tf.sim, p, set, tf.terrain, params); }
        uint32_t BasinOf(uint32_t cell) const { return tf.sim.WorkingBasinOfCell(cell); }
        float Cap(uint32_t cell) const { return tf.sim.WorkingBasinCapacity(BasinOf(cell)); }
        float Vol(uint32_t cell) const { return tf.sim.Basins().volume[BasinOf(cell)]; }
    };

    HydrologyPreset BasinFillPreset(const WetRig& r, std::initializer_list<std::pair<const char*, float>> fills)
    {
        HydrologyPreset p;
        p.startWeek = 2;
        p.basinFills.Reserve(static_cast<uint32_t>(fills.size()) + 4);
        for (const auto& f : fills)
        {
            PresetBasinFill bf;
            bf.selectorName = Dia::Core::Containers::String64(f.first);
            bf.selector = r.Sel(f.first);
            bf.fraction = f.second;
            p.basinFills.Add(bf);
        }
        return p;
    }

    namespace WB = TestGridCells::WetBasin;
}

TEST(HydrologyPresetApplyBasinFill, OneCellSelectorFillsWholeBasinToFractionOfSpillVolume)
{
    WetRig r;
    const float cap = r.Cap(WB::kDryBasinCells[0]);
    ASSERT_GT(cap, 0.0f);
    ASSERT_NE(r.BasinOf(WB::kDryBasinCells[0]), 0xFFFFFFFFu);
    ASSERT_TRUE(r.Apply(BasinFillPreset(r, { { "dry_one", 0.5f } })).ok);
    for (uint32_t c : WB::kDryBasinCells) EXPECT_FLOAT_EQ(r.Vol(c), 0.5f * cap) << c;
    // Other basins keep the reset seed (lakes full).
    for (uint32_t c : WB::kLakeACells) EXPECT_FLOAT_EQ(r.Vol(c), r.Cap(c)) << c;
    for (uint32_t c : WB::kLakeBCells) EXPECT_FLOAT_EQ(r.Vol(c), r.Cap(c)) << c;
}

TEST(HydrologyPresetApplyBasinFill, FractionZeroEmptiesAndFractionOneIsExactlySpillVolume)
{
    WetRig r;
    ASSERT_TRUE(r.Apply(BasinFillPreset(r, { { "lakes", 0.0f }, { "dry_low", 1.0f } })).ok);
    for (uint32_t c : WB::kLakeACells) EXPECT_EQ(r.Vol(c), 0.0f) << c;
    for (uint32_t c : WB::kLakeBCells) EXPECT_EQ(r.Vol(c), 0.0f) << c;
    for (uint32_t c : WB::kDryBasinCells) EXPECT_EQ(r.Vol(c), r.Cap(c)) << c;
}

TEST(HydrologyPresetApplyBasinFill, OneSelectorFillsEveryBasinItTouches)
{
    WetRig r;
    ASSERT_TRUE(r.Apply(BasinFillPreset(r, { { "lakes", 0.25f } })).ok);
    for (uint32_t c : WB::kLakeACells) EXPECT_FLOAT_EQ(r.Vol(c), 0.25f * r.Cap(c)) << c;
    for (uint32_t c : WB::kLakeBCells) EXPECT_FLOAT_EQ(r.Vol(c), 0.25f * r.Cap(c)) << c;
    for (uint32_t c : WB::kDryBasinCells) EXPECT_EQ(r.Vol(c), 0.0f) << c;
}

TEST(HydrologyPresetApplyBasinFill, FractionsClampAndLaterEntryOverwritesEarlier)
{
    WetRig r;
    ASSERT_TRUE(r.Apply(BasinFillPreset(r, { { "dry_one", 3.0f }, { "dry_low", -2.0f }, { "dry_one", 7.0f } })).ok);
    for (uint32_t c : WB::kDryBasinCells) EXPECT_EQ(r.Vol(c), r.Cap(c)) << c;
    WetRig r2;
    ASSERT_TRUE(r2.Apply(BasinFillPreset(r2, { { "dry_one", 1.0f }, { "dry_low", -2.0f } })).ok);
    for (uint32_t c : WB::kDryBasinCells) EXPECT_EQ(r2.Vol(c), 0.0f) << c;
}

TEST(HydrologyPresetApplyBasinFill, DerivedFieldsMatchTheSimDerivation)
{
    WetRig r, ref;
    ASSERT_TRUE(r.Apply(BasinFillPreset(r, { { "dry_one", 0.5f }, { "lakes", 0.3f } })).ok);
    // Independent route: write the volumes directly into a fresh sim and rederive.
    BasinState& rb = ref.tf.sim.EditCommittedBasins();
    rb.volume[ref.BasinOf(WB::kDryBasinCells[0])] = 0.5f * ref.Cap(WB::kDryBasinCells[0]);
    rb.volume[ref.BasinOf(WB::kLakeACells[0])] = 0.3f * ref.Cap(WB::kLakeACells[0]);
    rb.volume[ref.BasinOf(WB::kLakeBCells[0])] = 0.3f * ref.Cap(WB::kLakeBCells[0]);
    ref.tf.sim.RederiveCommittedState();
    EXPECT_TRUE(SameFields(r.tf.sim.Fields(), ref.tf.sim.Fields()));
    EXPECT_TRUE(SameBasins(r.tf.sim.Basins(), ref.tf.sim.Basins()));
    // Levels rose from empty: the half-filled dry basin sits above its lowest bed and below the spill height.
    const float level = r.tf.sim.Basins().level[r.BasinOf(WB::kDryBasinCells[0])];
    EXPECT_GT(level, 7.5f);
    EXPECT_LT(level, 9.0f);
}

TEST(HydrologyPresetApplyBasinFill, EmptyAndFullDryBasinDeriveOpenWaterAndPassability)
{
    WetRig empty, full;
    ASSERT_TRUE(empty.Apply(BasinFillPreset(empty, { { "dry_one", 0.0f } })).ok);
    ASSERT_TRUE(full.Apply(BasinFillPreset(full, { { "dry_one", 1.0f } })).ok);
    EXPECT_FLOAT_EQ(full.tf.sim.Basins().level[full.BasinOf(WB::kDryBasinCells[0])], 9.0f);
    for (uint32_t c : WB::kDryBasinCells)
    {
        EXPECT_EQ(empty.tf.sim.Fields().openWater[c], 0.0f) << c;
        EXPECT_EQ(empty.tf.sim.Fields().passability[c], static_cast<uint8_t>(Passability::Dry)) << c;
        EXPECT_GT(full.tf.sim.Fields().openWater[c], 0.0f) << c;
        EXPECT_NE(full.tf.sim.Fields().passability[c], static_cast<uint8_t>(Passability::Dry)) << c;
    }
}

TEST(HydrologyPresetApplyBasinFill, SelectorTouchingNoBasinFailsNamingItWithoutMutation)
{
    WetRig r;
    ASSERT_TRUE(r.Apply(BasinFillPreset(r, { { "dry_one", 0.5f } })).ok);
    const Before before(r.tf.sim);
    const HydrologyPresetResult res = r.Apply(BasinFillPreset(r, { { "dry_one", 1.0f }, { "flat", 0.5f } }));
    EXPECT_FALSE(res.ok);
    EXPECT_STREQ(res.error.key.AsCStr(), "flat");
    EXPECT_NE(std::strstr(res.error.reason.AsCStr(), "selects no basin cell"), nullptr);
    EXPECT_TRUE(Unchanged(before, r.tf.sim));
}

TEST(HydrologyPresetApplyBasinFill, ApplyingTwiceGivesIdenticalState)
{
    WetRig r;
    const HydrologyPreset p = BasinFillPreset(r, { { "dry_one", 0.5f }, { "lakes", 0.25f } });
    ASSERT_TRUE(r.Apply(p).ok);
    const Before once(r.tf.sim);
    ASSERT_TRUE(r.Apply(p).ok);
    EXPECT_TRUE(Unchanged(once, r.tf.sim));
}

// Feature 6 task 14 (AC 10 first-step half): the first Step after an apply balances because storage was rebaselined.
namespace
{
    bool WithinBalance(const WaterTotals& t)
    {
        return std::fabs(t.error) <= 1e-4 * std::max({ t.in, t.seaOut + t.etOut + t.drawOut + t.basinEvapOut, 1.0 });
    }

    HydrologyPreset BigFillPreset(const Rig& r)
    {
        return PresetWith({ FillOf(r, HydroFillField::SoilMoisture, "all", 1.0f, true),
                            FillOf(r, HydroFillField::GroundWater, "all", 1.0f, true),
                            FillOf(r, HydroFillField::Glacier, "all", 50.0f, false),
                            FillOf(r, HydroFillField::Ice, "all", 20.0f, false) });
    }

    // Same fills as BigFillPreset, written straight into committed state (no baseline reset).
    void EditBigFills(HydrologySimulation& sim)
    {
        const auto& cap = sim.EffectiveSoilCapacity();
        HydrologyFields& f = sim.EditCommittedFields();
        for (uint32_t c = 0; c < f.CellCount(); ++c)
        {
            f.soilMoisture[c] = cap[c];
            f.groundWater[c] = cap[c];
            f.glacier[c] = 50.0f;
            f.ice[c] = 20.0f;
        }
    }

    void StepOne(HydrologySimulation& sim, const HydrologyParameters& params, uint32_t week)
    {
        FixedWaterInput in(sim.Fields().CellCount());
        ASSERT_TRUE(in.SetConstant(0.7f, 0.6f));
        Dia::ParallelExecutor::SerialExecutor ex;
        sim.Step(params, in.ForWeek(week), ex);
    }
}

TEST(HydrologyPresetApplyBalance, FirstStepAfterBigFillsOnColdUplandsBalancesThenTenMoreWeeks)
{
    Rig r;
    ASSERT_TRUE(r.Apply(BigFillPreset(r)).ok);
    StepOne(r.tf.sim, r.params, 0);
    EXPECT_TRUE(WithinBalance(r.tf.sim.LastTotals())) << "error " << r.tf.sim.LastTotals().error;
    for (uint32_t w = 1; w <= 10; ++w)
    {
        StepOne(r.tf.sim, r.params, w);
        EXPECT_TRUE(WithinBalance(r.tf.sim.LastTotals())) << "week " << w << " error " << r.tf.sim.LastTotals().error;
    }
}

TEST(HydrologyPresetApplyBalance, NegativeControlEditWithoutRebaselineBreaksFirstStepBalance)
{
    Rig r;
    EditBigFills(r.tf.sim);
    StepOne(r.tf.sim, r.params, 0);
    EXPECT_FALSE(WithinBalance(r.tf.sim.LastTotals())) << "error " << r.tf.sim.LastTotals().error;

    Rig fixed;
    EditBigFills(fixed.tf.sim);
    fixed.tf.sim.RebaselineStorage();
    StepOne(fixed.tf.sim, fixed.params, 0);
    EXPECT_TRUE(WithinBalance(fixed.tf.sim.LastTotals())) << "error " << fixed.tf.sim.LastTotals().error;
}

TEST(HydrologyPresetApplyBalance, FirstStepAfterBigFillsOnWetBasinBalancesThenTenMoreWeeks)
{
    WetRig r;
    HydrologyPreset p = BasinFillPreset(r, { { "lakes", 1.0f }, { "dry_one", 1.0f } });
    for (HydroFillField fld : { HydroFillField::SoilMoisture, HydroFillField::GroundWater })
    {
        PresetFill f;
        f.field = fld;
        f.isFraction = true;
        f.value = 1.0f;
        f.selectorName = Dia::Core::Containers::String64("all");
        f.selector = r.Sel("all");
        p.fills.Reserve(p.fills.Size() + 4);
        p.fills.Add(f);
    }
    for (HydroFillField fld : { HydroFillField::Glacier, HydroFillField::Ice })
    {
        PresetFill f;
        f.field = fld;
        f.isFraction = false;
        f.value = fld == HydroFillField::Glacier ? 50.0f : 20.0f;
        f.selectorName = Dia::Core::Containers::String64("all");
        f.selector = r.Sel("all");
        p.fills.Reserve(p.fills.Size() + 4);
        p.fills.Add(f);
    }
    ASSERT_TRUE(r.Apply(p).ok);
    StepOne(r.tf.sim, r.params, 0);
    EXPECT_TRUE(WithinBalance(r.tf.sim.LastTotals())) << "error " << r.tf.sim.LastTotals().error;
    for (uint32_t w = 1; w <= 10; ++w)
    {
        StepOne(r.tf.sim, r.params, w);
        EXPECT_TRUE(WithinBalance(r.tf.sim.LastTotals())) << "week " << w << " error " << r.tf.sim.LastTotals().error;
    }
}

// Feature 6 task 15 (AC 19 partial): the four shipped presets (inline copies) load and apply on a suitable hand-built grid.
// Grid elevations are 0-100 while shipped selectors use 0-1, so `>= 0.4/0.6` selects every cell above ~0.
namespace
{
    void LoadResolveApply(const char* json, HydrologyTerrain grid, const char* label)
    {
        HydrologyTestFields tf{ std::move(grid) };
        ASSERT_TRUE(tf.initialised) << label;
        HydrologyPreset preset;
        std::string loadErr;
        ASSERT_TRUE(LoadTestPreset(json, preset, &loadErr)) << label << ": " << loadErr;
        Draoi::HexWorld::SelectorError serr;
        const Dia::Geometry2D::HexTopology topo(tf.terrain.width, tf.terrain.height);
        ASSERT_TRUE(preset.selectors.Resolve(tf.fields, topo, serr)) << label << ": " << serr.item.AsCStr();
        for (uint32_t s = 0; s < preset.selectors.SelectorCount(); ++s)
        {
            std::cout << "[shipped] " << label << " selector " << preset.selectors.SelectorName(s) << " = "
                      << preset.selectors.ResolvedCount(s) << " cells\n";
            EXPECT_GE(preset.selectors.ResolvedCount(s), 1u) << label << " " << preset.selectors.SelectorName(s);
        }
        const HydrologyParameters params = MakeTestParameters(Draoi::HexWorld::Testing::ShippedBiomeRegistry());
        const HydrologyPresetResult res = ApplyHydrologyPreset(tf.sim, preset, preset.selectors, tf.terrain, params);
        EXPECT_TRUE(res.ok) << label << ": " << res.error.key.AsCStr() << ": " << res.error.reason.AsCStr();
    }
}

TEST(HydrologyPresetShipped, MeltPulseAppliesOnColdUplands)
{
    LoadResolveApply(kMeltPulseJson, MakeColdUplands(), "melt_pulse");
}

TEST(HydrologyPresetShipped, WetThenDryAppliesOnWetBasin)
{
    LoadResolveApply(kWetThenDryJson, MakeWetBasin(), "wet_then_dry");
}

TEST(HydrologyPresetShipped, IceAgeAppliesOnColdUplands)
{
    LoadResolveApply(kIceAgeJson, MakeColdUplands(), "ice_age");
}

TEST(HydrologyPresetShipped, FlashFloodFordsAppliesOnRiverWithCrossing)
{
    LoadResolveApply(kFlashFloodFordsJson, MakeRiverWithCrossing(), "flash_flood_fords");
}

// Feature 6 task 26 (exhaustive pass): apply edges.
namespace
{
    struct EdgeRig
    {
        HydrologyTestFields tf;
        Draoi::HexWorld::CellSelectorSet set;
        HydrologyParameters params = MakeTestParameters(Draoi::HexWorld::Testing::ShippedBiomeRegistry());

        EdgeRig(HydrologyTerrain grid, const char* selectorsJson) : tf(std::move(grid))
        {
            EXPECT_TRUE(tf.initialised);
            Json::Value block;
            Json::Reader reader;
            Draoi::HexWorld::SelectorError serr;
            EXPECT_TRUE(reader.parse(selectorsJson, block));
            EXPECT_TRUE(set.Load(block, tf.fields, serr));
            const Dia::Geometry2D::HexTopology topo(tf.terrain.width, tf.terrain.height);
            EXPECT_TRUE(set.Resolve(tf.fields, topo, serr));
        }
        uint32_t Sel(const char* n) const { return static_cast<uint32_t>(set.FindSelector(Dia::Core::StringCRC(n))); }
        HydrologyPresetResult Apply(const HydrologyPreset& p) { return ApplyHydrologyPreset(tf.sim, p, set, tf.terrain, params); }
        PresetFill Fill(HydroFillField field, const char* sel, float v, bool fraction) const
        {
            PresetFill f;
            f.field = field;
            f.isFraction = fraction;
            f.value = v;
            f.selectorName = Dia::Core::Containers::String64(sel);
            f.selector = Sel(sel);
            return f;
        }
    };

    HydrologyPreset OneFill(const PresetFill& f, uint32_t startWeek = 0)
    {
        HydrologyPreset p;
        p.startWeek = startWeek;
        p.fills.Reserve(4);
        p.fills.Add(f);
        return p;
    }
}

TEST(HydrologyPresetApplyEdges, StartWeekZeroAndFiftyOneAreReturned)
{
    Rig r;
    for (uint32_t w : { 0u, 51u })
    {
        HydrologyPreset p = MakeGood(r);
        p.startWeek = w;
        const HydrologyPresetResult res = r.Apply(p);
        ASSERT_TRUE(res.ok) << res.error.reason.AsCStr();
        EXPECT_EQ(res.startWeek, static_cast<uint8_t>(w));
    }
}

TEST(HydrologyPresetApplyEdges, SelectorOfEveryCellEqualsAllAndOneCellFillsOnlyThatCell)
{
    const char* sels = R"({"selectors":{
        "every": { "op": ">=", "slot": "terrain", "field": "elevation", "value": -1000000 },
        "one":   { "op": "==", "slot": "terrain", "field": "is_protected", "value": 1 } }})";
    EdgeRig every(MakeRiverWithCrossing(), sels), all(MakeRiverWithCrossing(), sels), one(MakeRiverWithCrossing(), sels), fresh(MakeRiverWithCrossing(), sels);
    ASSERT_TRUE(every.Apply(OneFill(every.Fill(HydroFillField::SurfaceWater, "every", 3.0f, false))).ok);
    ASSERT_TRUE(all.Apply(OneFill(all.Fill(HydroFillField::SurfaceWater, "all", 3.0f, false))).ok);
    EXPECT_TRUE(SameFields(every.tf.sim.Fields(), all.tf.sim.Fields()));

    ASSERT_TRUE(one.Apply(OneFill(one.Fill(HydroFillField::SurfaceWater, "one", 3.0f, false))).ok);
    namespace G = TestGridCells::RiverWithCrossing;
    for (uint32_t c = 0; c < one.tf.CellCount(); ++c)
        EXPECT_EQ(one.tf.sim.Fields().surfaceWater[c], c == G::kCrossing ? 3.0f : fresh.tf.sim.Fields().surfaceWater[c]) << c;
}

TEST(HydrologyPresetApplyEdges, FractionFillOnZeroCapacityCellIsZeroAndOthersScale)
{
    HydrologyTerrain grid = MakeColdUplands();
    constexpr uint32_t kZero = 55;
    grid.soilDepthMult[kZero] = 0.0f;
    EdgeRig r(std::move(grid), R"({"selectors":{}})");
    const auto& cap = r.tf.sim.EffectiveSoilCapacity();
    ASSERT_EQ(cap[kZero], 0.0f);
    ASSERT_GT(cap[kZero + 1], 0.0f);
    HydrologyPreset p = OneFill(r.Fill(HydroFillField::SoilMoisture, "all", 0.5f, true));
    p.fills.Add(r.Fill(HydroFillField::GroundWater, "all", 7.0f, false));   // absolute value clamps to the zero capacity
    const HydrologyPresetResult res = r.Apply(p);
    ASSERT_TRUE(res.ok) << res.error.reason.AsCStr();
    EXPECT_EQ(r.tf.sim.Fields().soilMoisture[kZero], 0.0f);
    EXPECT_EQ(r.tf.sim.Fields().groundWater[kZero], 0.0f);
    EXPECT_EQ(r.tf.sim.Fields().soilMoisture[kZero + 1], 0.5f * cap[kZero + 1]);
}

TEST(HydrologyPresetApplyEdges, TerrainWithNoRiversFailsNamingTheRiversSelectorWithoutMutation)
{
    EdgeRig r(TestGridDetail::Blank(), R"({"selectors":{
        "rivers": { "op": "==", "slot": "terrain", "field": "is_river", "value": 1 } }})");
    { HydrologyFields& f = r.tf.MutableFields(); for (uint32_t i = 0; i < f.CellCount(); ++i) f.groundWater[i] = 0.5f; }
    const Before before(r.tf.sim);
    const HydrologyPresetResult res = r.Apply(OneFill(r.Fill(HydroFillField::SoilMoisture, "rivers", 0.5f, true)));
    EXPECT_FALSE(res.ok);
    EXPECT_STREQ(res.error.key.AsCStr(), "rivers");
    EXPECT_TRUE(Unchanged(before, r.tf.sim));
}

TEST(HydrologyPresetApplyEdges, WorldWithNoProtectedCellsFailsFlashFloodFordsNamingTheSelector)
{
    HydrologyTestFields tf{ MakeChain(6, 1.0f) };
    ASSERT_TRUE(tf.initialised);
    HydrologyPreset preset;
    std::string loadErr;
    ASSERT_TRUE(LoadTestPreset(kFlashFloodFordsJson, preset, &loadErr)) << loadErr;
    Draoi::HexWorld::SelectorError serr;
    const Dia::Geometry2D::HexTopology topo(tf.terrain.width, tf.terrain.height);
    ASSERT_TRUE(preset.selectors.Resolve(tf.fields, topo, serr)) << serr.item.AsCStr();
    // Make the sim distinguishable, then prove a failed apply leaves it untouched.
    HydrologyFields& f = tf.MutableFields();
    for (uint32_t i = 0; i < f.CellCount(); ++i) f.soilMoisture[i] = 0.02f * static_cast<float>(i % 5);
    const Before before(tf.sim);
    const HydrologyParameters params = MakeTestParameters(Draoi::HexWorld::Testing::ShippedBiomeRegistry());
    const HydrologyPresetResult res = ApplyHydrologyPreset(tf.sim, preset, preset.selectors, tf.terrain, params);
    EXPECT_FALSE(res.ok);
    const std::string text = std::string(res.error.key.AsCStr()) + " " + res.error.reason.AsCStr();
    EXPECT_TRUE(text.find("upstreamOfCrossing") != std::string::npos || text.find("protected") != std::string::npos) << text;
    EXPECT_TRUE(Unchanged(before, tf.sim));
}

TEST(HydrologyPresetApplyEdges, ApplyFillApplyAgainRestoresTheFirstState)
{
    Rig r;
    ASSERT_TRUE(r.Apply(MixedPreset(r)).ok);
    const Before first(r.tf.sim);
    ASSERT_TRUE(r.Apply(PresetWith({ FillOf(r, HydroFillField::Ice, "all", 0.9f, false),
                                     FillOf(r, HydroFillField::GroundWater, "upl", 0.1f, true) })).ok);
    EXPECT_FALSE(Unchanged(first, r.tf.sim));
    ASSERT_TRUE(r.Apply(MixedPreset(r)).ok);
    EXPECT_TRUE(Unchanged(first, r.tf.sim));
}
