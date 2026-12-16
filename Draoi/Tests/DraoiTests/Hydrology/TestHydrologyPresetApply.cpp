#include <gtest/gtest.h>
#include <DraoiHexWorldHydrology/HydrologyPresetApply.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestFields.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldHydrology/HydrologyLatch.h>

#include <cstring>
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
