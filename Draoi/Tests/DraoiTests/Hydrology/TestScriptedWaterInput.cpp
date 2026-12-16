#include <gtest/gtest.h>
#include <DraoiHexWorldHydrology/ScriptedWaterInput.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestFields.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>

#include <cstring>

using namespace Draoi::HexWorld::Hydrology;

// Feature 6 task 10 (AC 11-14). Grid MakeColdUplands (10 wide): `upl` = elevation >= 80 = cells 0..29, `top` = latitude <= 0
// = row 0 = cells 0..9 (a subset of upl).
namespace
{
    const char* kSelectors = R"({"selectors":{
        "upl": { "op": ">=", "slot": "terrain", "field": "elevation", "value": 80 },
        "top": { "op": "<=", "slot": "terrain", "field": "latitude", "value": 0 } }})";

    struct Rig
    {
        HydrologyTestFields           tf{ MakeColdUplands() };
        Draoi::HexWorld::CellSelectorSet set;
        Draoi::HexWorld::SelectorError   serr;

        Rig()
        {
            Json::Value block;
            Json::Reader reader;
            EXPECT_TRUE(reader.parse(kSelectors, block));
            EXPECT_TRUE(set.Load(block, tf.fields, serr));
            EXPECT_TRUE(set.Resolve(tf.fields, tf.CellCount(), serr));
        }
        uint32_t Sel(const char* n) const { return static_cast<uint32_t>(set.FindSelector(Dia::Core::StringCRC(n))); }
    };

    void SetInput(PhaseInput& in, float base) { in.present = true; in.base = base; }
    void AddWhere(PhaseInput& in, const char* name, uint32_t sel, float v)
    {
        PresetWhere& w = in.where[in.whereCount++];
        w.selectorName = Dia::Core::Containers::String64(name);
        w.selector = sel;
        w.value = v;
    }
    void AddPhase(HydrologyPreset& p, const PresetPhase& ph)
    {
        if (p.phases.Capacity() < p.phases.Size() + 1) p.phases.Reserve(p.phases.Size() + 4);
        p.phases.Add(ph);
    }

    // Phase A (3 weeks): water 0.1 (upl 0.5, then top 0.9), temp 0.2, snow 0.0 (top 0.7), glacier 0.3, melt on upl 0.25 x 2.
    // Phase B (2 weeks): water 0.4 + 0.05 * season, temp 0.6 + 0.1 * season; snow / glacier absent.
    HydrologyPreset MakePreset(const Rig& r)
    {
        HydrologyPreset p;
        PresetPhase a;
        a.weeks = 3;
        SetInput(a.waterToGround, 0.1f);
        AddWhere(a.waterToGround, "upl", r.Sel("upl"), 0.5f);
        AddWhere(a.waterToGround, "top", r.Sel("top"), 0.9f);
        SetInput(a.temperature, 0.2f);
        SetInput(a.snowPack, 0.0f);
        AddWhere(a.snowPack, "top", r.Sel("top"), 0.7f);
        SetInput(a.glacierInput, 0.3f);
        a.melt.present = true;
        a.melt.selectorName = Dia::Core::Containers::String64("upl");
        a.melt.selector = r.Sel("upl");
        a.melt.perWeek = 0.25f;
        a.melt.weeks = 2;
        AddPhase(p, a);
        PresetPhase b;
        b.weeks = 2;
        SetInput(b.waterToGround, 0.4f);
        b.waterToGround.hasSeasonAmplitude = true;
        b.waterToGround.seasonAmplitude = 0.05f;
        SetInput(b.temperature, 0.6f);
        b.temperature.hasSeasonAmplitude = true;
        b.temperature.seasonAmplitude = 0.1f;
        AddPhase(p, b);
        return p;
    }

    struct Snapshot { std::vector<float> w, t, s, g; };
    Snapshot Grab(const WaterInput& in, uint32_t n)
    {
        Snapshot s;
        s.w.assign(in.waterToGround, in.waterToGround + n);
        s.t.assign(in.temperature, in.temperature + n);
        s.s.assign(in.snowPack, in.snowPack + n);
        s.g.assign(in.glacierInput, in.glacierInput + n);
        return s;
    }
}

TEST(ScriptedWaterInput, TotalWeeksIsPhaseSum)
{
    Rig r;
    ASSERT_TRUE(r.tf.initialised);
    HydrologyPreset p = MakePreset(r);
    ScriptedWaterInput in;
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(in.Build(p, r.set, r.tf.fields, err));
    EXPECT_EQ(in.TotalWeeks(), 5u);
    EXPECT_EQ(in.TotalWeeks(), p.TotalWeeks());
}

TEST(ScriptedWaterInput, PhaseValuesWhereOverridesAndMelt)
{
    Rig r;
    ASSERT_TRUE(r.tf.initialised);
    HydrologyPreset p = MakePreset(r);
    ScriptedWaterInput in;
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(in.Build(p, r.set, r.tf.fields, err));
    const uint32_t n = r.tf.CellCount();

    for (uint32_t week = 0; week < 3; ++week)
    {
        const Snapshot s = Grab(in.ForWeek(week, r.tf.sim), n);
        const float melt = week < 2 ? 0.25f : 0.0f;
        for (uint32_t c = 0; c < n; ++c)
        {
            const bool top = c < 10, upl = c < 30;
            float w = top ? 0.9f : (upl ? 0.5f : 0.1f);   // later where (top) wins on the overlap
            if (upl) w += melt;                           // melt only on its selector, only in its weeks
            EXPECT_EQ(s.w[c], w) << "week " << week << " cell " << c;
            EXPECT_EQ(s.t[c], 0.2f);
            EXPECT_EQ(s.s[c], top ? 0.7f : 0.0f);
        }
    }
}

TEST(ScriptedWaterInput, SeasonalTermIsTheTableExactly)
{
    Rig r;
    ASSERT_TRUE(r.tf.initialised);
    HydrologyPreset p = MakePreset(r);
    ScriptedWaterInput in;
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(in.Build(p, r.set, r.tf.fields, err));
    for (uint32_t week = 3; week < 5; ++week)
    {
        const WaterInput w = in.ForWeek(week, r.tf.sim);
        EXPECT_EQ(w.waterToGround[79], 0.4f + 0.05f * ScriptedWaterInput::kSeasonTable[week % 52]);
        EXPECT_EQ(w.temperature[79], 0.6f + 0.1f * ScriptedWaterInput::kSeasonTable[week % 52]);
        EXPECT_EQ(w.snowPack[79], 0.0f);   // absent input is neutral
    }
    for (uint32_t i = 0; i < 52; ++i)
    {
        EXPECT_GE(ScriptedWaterInput::kSeasonTable[i], -1.0f);
        EXPECT_LE(ScriptedWaterInput::kSeasonTable[i], 1.0f);
    }
}

TEST(ScriptedWaterInput, GlacierInputOnlyOnEligibleCells)
{
    Rig r;
    ASSERT_TRUE(r.tf.initialised);
    r.tf.MutableFields().glacierEligible[3] = 1;
    r.tf.MutableFields().glacierEligible[55] = 1;
    HydrologyPreset p = MakePreset(r);
    ScriptedWaterInput in;
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(in.Build(p, r.set, r.tf.fields, err));
    const uint32_t n = r.tf.CellCount();
    const Snapshot s = Grab(in.ForWeek(0, r.tf.sim), n);
    for (uint32_t c = 0; c < n; ++c) EXPECT_EQ(s.g[c], (c == 3 || c == 55) ? 0.3f : 0.0f) << "cell " << c;
    const WaterInput w = in.ForWeek(0, r.tf.sim);
    EXPECT_EQ(w.extraWater, nullptr);
    EXPECT_EQ(w.sinks.etMultiplier, nullptr);
    EXPECT_EQ(w.sinks.draw, nullptr);
}

TEST(ScriptedWaterInput, TwoBuildsAreBitwiseIdentical)
{
    Rig r;
    ASSERT_TRUE(r.tf.initialised);
    r.tf.MutableFields().glacierEligible[3] = 1;
    HydrologyPreset p = MakePreset(r);
    ScriptedWaterInput a, b;
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(a.Build(p, r.set, r.tf.fields, err));
    ASSERT_TRUE(b.Build(p, r.set, r.tf.fields, err));
    const uint32_t n = r.tf.CellCount();
    for (uint32_t week = 0; week < 8; ++week)
    {
        const Snapshot x = Grab(a.ForWeek(week, r.tf.sim), n), y = Grab(b.ForWeek(week, r.tf.sim), n);
        EXPECT_EQ(0, std::memcmp(x.w.data(), y.w.data(), n * sizeof(float)));
        EXPECT_EQ(0, std::memcmp(x.t.data(), y.t.data(), n * sizeof(float)));
        EXPECT_EQ(0, std::memcmp(x.s.data(), y.s.data(), n * sizeof(float)));
        EXPECT_EQ(0, std::memcmp(x.g.data(), y.g.data(), n * sizeof(float)));
    }
}

TEST(ScriptedWaterInput, RepeatsLastWeekPastTheEnd)
{
    Rig r;
    ASSERT_TRUE(r.tf.initialised);
    HydrologyPreset p = MakePreset(r);
    ScriptedWaterInput in;
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(in.Build(p, r.set, r.tf.fields, err));
    const uint32_t n = r.tf.CellCount();
    const Snapshot last = Grab(in.ForWeek(in.TotalWeeks() - 1, r.tf.sim), n);
    for (uint32_t week : { 5u, 6u, 400u })
    {
        const Snapshot s = Grab(in.ForWeek(week, r.tf.sim), n);
        EXPECT_EQ(last.w, s.w);
        EXPECT_EQ(last.t, s.t);
        EXPECT_EQ(last.s, s.s);
        EXPECT_EQ(last.g, s.g);
    }
}

TEST(ScriptedWaterInput, BuildFailsNamingUnresolvableSelector)
{
    Rig r;
    ASSERT_TRUE(r.tf.initialised);
    HydrologyPreset p;
    PresetPhase a;
    a.weeks = 1;
    SetInput(a.snowPack, 0.0f);
    AddWhere(a.snowPack, "nowhere", 99, 1.0f);
    AddPhase(p, a);
    ScriptedWaterInput in;
    Dia::Core::Containers::String256 err;
    EXPECT_FALSE(in.Build(p, r.set, r.tf.fields, err));
    EXPECT_NE(std::strstr(err.AsCStr(), "nowhere"), nullptr) << err.AsCStr();
    EXPECT_EQ(in.TotalWeeks(), 0u);

    HydrologyPreset q;
    PresetPhase m;
    m.weeks = 1;
    m.melt.present = true;
    m.melt.selectorName = Dia::Core::Containers::String64("ghost");
    AddPhase(q, m);
    EXPECT_FALSE(in.Build(q, r.set, r.tf.fields, err));
    EXPECT_NE(std::strstr(err.AsCStr(), "ghost"), nullptr) << err.AsCStr();
}

// Feature 6 task 26 (exhaustive pass): a melt window longer than its phase stops at the phase end.
TEST(ScriptedWaterInput, MeltWindowLongerThanItsPhaseStopsAtPhaseEnd)
{
    Rig r;
    ASSERT_TRUE(r.tf.initialised);
    HydrologyPreset p;
    PresetPhase a;
    a.weeks = 2;
    SetInput(a.waterToGround, 0.1f);
    a.melt.present = true;
    a.melt.selectorName = Dia::Core::Containers::String64("upl");
    a.melt.selector = r.Sel("upl");
    a.melt.perWeek = 0.25f;
    a.melt.weeks = 10;   // longer than the 2-week phase
    AddPhase(p, a);
    PresetPhase b;
    b.weeks = 3;
    SetInput(b.waterToGround, 0.1f);
    AddPhase(p, b);
    ScriptedWaterInput in;
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(in.Build(p, r.set, r.tf.fields, err));
    const uint32_t n = r.tf.CellCount();
    for (uint32_t week = 0; week < 5; ++week)
    {
        const Snapshot s = Grab(in.ForWeek(week, r.tf.sim), n);
        for (uint32_t c = 0; c < n; ++c)
            EXPECT_EQ(s.w[c], (week < 2 && c < 30) ? 0.1f + 0.25f : 0.1f) << "week " << week << " cell " << c;
    }
}
