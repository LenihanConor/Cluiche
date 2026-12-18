// A4 Weather Feature 6 (presets-and-regression.plan.md): weather preset application.
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/InlandDirection.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>

#include <vector>
#include <cmath>
#include <cstring>
#include <string>
#include <DiaAttribute/ParameterFile.h>
#include <DiaAttribute/Testing/AttributeTestHelpers.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>
#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/WeatherPresetApply.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

// ---- InlandDirection block (Row 6) ----
namespace
{
    using Dia::Geometry2D::HexTopology;
    using Draoi::HexWorld::Weather::InlandKind;
    using Draoi::HexWorld::Weather::ResolveInlandDirectionFromWater;
    using Draoi::HexWorld::Weather::ResolveInlandDirection;

    // Water at the cell neighbouring `centre` in direction `waterDir`.
    bool ResolveSingleWater(const HexTopology& topo, uint32_t centre, uint32_t waterDir, InlandKind kind, uint8_t& out)
    {
        std::vector<uint8_t> water(topo.CellCount(), 0);
        water[topo.NeighbourAt(centre, waterDir)] = 1;
        return ResolveInlandDirectionFromWater(topo, water.data(), &centre, 1, kind, out);
    }
}

TEST(InlandDirection, SingleWaterNeighbourPointsAwayFromIt)
{
    const HexTopology topo(3, 3);
    const uint32_t centre = topo.ToIndex({ 1, 1 });
    for (uint32_t d = 0; d < 6; ++d)
    {
        uint8_t inland = 99, seaward = 99;
        ASSERT_TRUE(ResolveSingleWater(topo, centre, d, InlandKind::Inland, inland));
        ASSERT_TRUE(ResolveSingleWater(topo, centre, d, InlandKind::Seaward, seaward));
        EXPECT_EQ(inland, (d + 3) % 6) << d;
        EXPECT_EQ(seaward, d) << d;
    }
}

TEST(InlandDirection, SameOnScreenDirectionOnOddAndEvenColumns)
{
    const HexTopology topo(5, 5);
    for (uint32_t d = 0; d < 6; ++d)
    {
        uint8_t odd = 99, even = 99;
        ASSERT_TRUE(ResolveSingleWater(topo, topo.ToIndex({ 1, 2 }), d, InlandKind::Inland, odd));
        ASSERT_TRUE(ResolveSingleWater(topo, topo.ToIndex({ 2, 2 }), d, InlandKind::Inland, even));
        EXPECT_EQ(odd, (d + 3) % 6) << d;
        EXPECT_EQ(even, (d + 3) % 6) << d;
    }
}

TEST(InlandDirection, OceanOnWestColumnGivesEastInlandWestSeaward)
{
    const HexTopology topo(6, 4);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    std::vector<uint32_t> selector;
    for (int y = 0; y < 4; ++y)
    {
        water[topo.ToIndex({ 0, y })] = 1;
        // Interior rows only: top/bottom rows lose NE/SE neighbours off-grid, which would add a vertical component.
        if (y >= 1 && y <= 2) { for (int x = 2; x < 6; ++x) { selector.push_back(topo.ToIndex({ x, y })); } }
    }
    uint8_t inland = 99, seaward = 99;
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(),
                                                static_cast<uint32_t>(selector.size()), InlandKind::Inland, inland));
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(),
                                                static_cast<uint32_t>(selector.size()), InlandKind::Seaward, seaward));
    // Due east / due west is a snap tie; first selector cell is column 2 (even), row 1: east -> 5, west -> 3.
    EXPECT_EQ(inland, 5);
    EXPECT_EQ(seaward, 3);
}

TEST(InlandDirection, OddFirstColumnBreaksEastWestTiesToTheOddValues)
{
    const HexTopology topo(6, 4);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    std::vector<uint32_t> selector;
    for (int y = 0; y < 4; ++y)
    {
        water[topo.ToIndex({ 0, y })] = 1;
        // Interior rows, an even number of columns (1..4), so the odd/even offsets cancel exactly.
        if (y >= 1 && y <= 2) { for (int x = 1; x < 5; ++x) { selector.push_back(topo.ToIndex({ x, y })); } }
    }
    uint8_t inland = 99, seaward = 99;
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(),
                                                static_cast<uint32_t>(selector.size()), InlandKind::Inland, inland));
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(),
                                                static_cast<uint32_t>(selector.size()), InlandKind::Seaward, seaward));
    EXPECT_EQ(inland, 0);
    EXPECT_EQ(seaward, 2);
}

TEST(InlandDirection, OppositeWaterNeighboursCancelToNoDirection)
{
    const HexTopology topo(5, 5);
    const uint32_t centre = topo.ToIndex({ 2, 2 });
    for (uint32_t d = 0; d < 3; ++d)
    {
        std::vector<uint8_t> water(topo.CellCount(), 0);
        water[topo.NeighbourAt(centre, d)] = 1;
        water[topo.NeighbourAt(centre, d + 3)] = 1;
        uint8_t out = 77;
        EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, water.data(), &centre, 1, InlandKind::Inland, out)) << d;
        EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, water.data(), &centre, 1, InlandKind::Seaward, out)) << d;
        EXPECT_EQ(out, 77);
    }
}

TEST(InlandDirection, AllWaterOrNoWaterIsNoDirection)
{
    const HexTopology topo(4, 4);
    std::vector<uint32_t> all;
    for (uint32_t c = 0; c < topo.CellCount(); ++c) { all.push_back(c); }
    uint8_t out = 77;
    std::vector<uint8_t> none(topo.CellCount(), 0), full(topo.CellCount(), 1);
    for (InlandKind kind : { InlandKind::Inland, InlandKind::Seaward })
    {
        EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, none.data(), all.data(), 16, kind, out));
        EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, full.data(), all.data(), 16, kind, out));
    }
}

TEST(InlandDirection, EmptySelectorIsNoDirection)
{
    const HexTopology topo(3, 3);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    water[0] = 1;
    uint8_t out = 77;
    EXPECT_FALSE(ResolveInlandDirectionFromWater(topo, water.data(), nullptr, 0, InlandKind::Inland, out));
}

TEST(InlandDirection, GridEdgeNeighboursContributeNothing)
{
    // Selector cell in the corner: only in-grid neighbours count, no out-of-range reads.
    const HexTopology topo(3, 3);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    water[topo.ToIndex({ 2, 2 })] = 1;
    const uint32_t corner = topo.ToIndex({ 0, 0 });
    uint8_t out = 99;
    EXPECT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), &corner, 1, InlandKind::Inland, out));
    EXPECT_LT(out, 6);
}

TEST(InlandDirection, UsesMultiSourceStepsDistanceFromCornerWater)
{
    const HexTopology topo(7, 7);
    std::vector<uint8_t> water(topo.CellCount(), 0);
    water[topo.ToIndex({ 0, 0 })] = 1;
    std::vector<uint32_t> selector;
    for (uint32_t c = 0; c < topo.CellCount(); ++c) { selector.push_back(c); }

    // Reference distance field from the shared helper.
    std::vector<Dia::Pathfinding::StepSeed> seeds{ { topo.ToIndex({ 0, 0 }), 0u, 0u } };
    std::vector<uint32_t> steps(topo.CellCount(), Dia::Pathfinding::kUnreached);
    const Dia::Pathfinding::HexNeighbours graph(topo);
    Dia::Pathfinding::GridSearchScratch scratch;
    Dia::Pathfinding::MultiSourceSteps(graph, seeds.data(), 1, [](uint32_t) { return true; },
                                       topo.CellCount(), steps.data(), nullptr, scratch);

    uint8_t viaHelper = 99, viaMask = 98;
    ASSERT_TRUE(ResolveInlandDirection(topo, steps.data(), selector.data(), topo.CellCount(), InlandKind::Inland, viaHelper));
    ASSERT_TRUE(ResolveInlandDirectionFromWater(topo, water.data(), selector.data(), topo.CellCount(), InlandKind::Inland, viaMask));
    EXPECT_EQ(viaHelper, viaMask);
    // Water in the north-west corner: inland is toward the south-east half-plane (SE = 5 or S = 4).
    EXPECT_TRUE(viaMask == 5 || viaMask == 4) << int(viaMask);
}

TEST(InlandDirection, UnreachedCellsContributeNothing)
{
    const HexTopology topo(3, 3);
    std::vector<uint32_t> dist(topo.CellCount(), Dia::Pathfinding::kUnreached);
    const uint32_t centre = topo.ToIndex({ 1, 1 });
    uint8_t out = 77;
    EXPECT_FALSE(ResolveInlandDirection(topo, dist.data(), &centre, 1, InlandKind::Inland, out));
}
// ---- end InlandDirection block ----


// ---- ApplyPreset (Row 9) ----
namespace
{
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;

    constexpr float kPiF = 3.14159265358979323846f;

    Json::Value ParseJson(const std::string& text)
    {
        Json::Value v;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, v)) << text;
        return v;
    }

    const char* kSelectors = R"("selectors": {
        "ocean": { "op": "!=", "slot": "terrain", "field": "water_source", "value": 0 },
        "high":  { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.6 },
        "none":  { "op": ">=", "slot": "terrain", "field": "elevation", "value": 5.0 }
      })";

    std::string PresetText(const std::string& season, const std::string& fills, const std::string& forcings,
                           const std::string& selectors = kSelectors)
    {
        return std::string("{\"format\":\"draoi.weather_preset\",\"version\":1,\"name\":\"t\",\"season\":\"") + season + "\"," +
               selectors + ",\"fills\":[" + fills + "],\"forcings\":[" + forcings + "]}";
    }

    struct Snap
    {
        WeatherFields fields;
        uint32_t forcings = 0, sets = 0;
        uint64_t week = 0;
        std::vector<WeatherForcing> list;
        std::vector<uint32_t> setCounts;
        bool inFlight = false;
    };

    Snap Take(const WeatherSimulation& sim)
    {
        Snap s;
        WT::CloneFields(sim.Fields(), s.fields);
        s.forcings = sim.ForcingCount();
        s.sets = sim.CellSetCount();
        s.week = sim.GetCommittedWeek();
        s.inFlight = sim.StepInFlight();
        for (uint32_t i = 0; i < sim.LiveForcings().Size(); ++i) s.list.push_back(sim.LiveForcings()[i]);
        for (uint32_t i = 0; i < sim.CellSetCount(); ++i) s.setCounts.push_back(sim.LiveCellSets().counts[i]);
        return s;
    }

    bool Same(const Snap& a, const Snap& b)
    {
        if (!WT::SameFields(a.fields, b.fields) || a.forcings != b.forcings || a.sets != b.sets || a.week != b.week
            || a.inFlight != b.inFlight || a.setCounts != b.setCounts || a.list.size() != b.list.size())
            return false;
        for (size_t i = 0; i < a.list.size(); ++i)
        {
            const WeatherForcing& x = a.list[i];
            const WeatherForcing& y = b.list[i];
            if (x.kind != y.kind || x.cell != y.cell || x.cellSet != y.cellSet || x.value != y.value
                || x.value2 != y.value2 || x.weeksRemaining != y.weeksRemaining)
                return false;
        }
        return true;
    }

    struct Fix
    {
        WT::CoastRange coast;
        WeatherParameters params;
        WeatherSimulation sim;
        Dia::Geometry2D::HexTopology topo;
        Dia::ParallelExecutor::SerialExecutor serial;

        Fix() : coast(WT::MakeCoastRange(40, 24)), params(WT::MakeTestParams()), topo(40, 24)
        {
            EXPECT_TRUE(sim.Initialise(coast.terrain, params, WT::TestRegistry()));
        }

        uint32_t N() const { return 40 * 24; }

        bool Load(const std::string& text, WeatherPreset& p)
        {
            PresetError err;
            const bool ok = LoadWeatherPreset(ParseJson(text), *coast.fields, p, err);
            EXPECT_TRUE(ok) << err.key.AsCStr() << ": " << err.reason.AsCStr();
            return ok && Resolve(p);
        }

        bool Resolve(WeatherPreset& p)
        {
            SelectorError se;
            const bool ok = p.selectors.Resolve(*coast.fields, topo, se);
            EXPECT_TRUE(ok) << se.reason.AsCStr();
            return ok;
        }

        PresetResult Apply(const WeatherPreset& p, Dia::Attribute::ParameterFile* pf = nullptr)
        {
            return ApplyPreset(sim, p, params, WT::TestRegistry(), p.selectors, pf);
        }

        void StepWeeks(uint32_t weeks, uint32_t startWeek = 0)
        {
            HydrologyInputs hydro;
            InfluenceSnapshot influences;
            for (uint32_t w = 0; w < weeks; ++w)
                sim.Step(params, Season::Spring, (startWeek + w) % 52, WT::TestRegistry(), nullptr, hydro, influences, serial);
        }
    };

    std::string Wind(const char* where, const char* dir, int weeks, double speed = 0.7)
    {
        const std::string d = dir;
        const std::string dirKey = (d == "inland" || d == "seaward") ? "\"direction\":\"" + d + "\"" : "\"angleDegrees\":" + d;
        return std::string("{\"kind\":\"WindOverride\",\"where\":\"") + where + "\"," + dirKey +
               ",\"speed\":" + std::to_string(speed) + ",\"weeks\":" + std::to_string(weeks) + "}";
    }
}

TEST(WeatherPresetApplyValidation, FillOverEmptySelectorFailsNamingItAndChangesNothing)
{
    Fix f;
    f.StepWeeks(5);
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", R"({"field":"moisture","value":0.5,"where":"none"})", ""), p));
    const Snap before = Take(f.sim);
    const PresetResult r = f.Apply(p);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(std::string(r.error.reason.AsCStr()).find("none"), std::string::npos) << r.error.reason.AsCStr();
    EXPECT_TRUE(Same(before, Take(f.sim)));
}

TEST(WeatherPresetApplyValidation, ForcingOverEmptySelectorFailsNamingItAndChangesNothing)
{
    Fix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", "", R"({"kind":"PressureHold","where":"none","value":0.2,"weeks":3})"), p));
    const Snap before = Take(f.sim);
    const PresetResult r = f.Apply(p);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(std::string(r.error.reason.AsCStr()).find("none"), std::string::npos);
    EXPECT_TRUE(Same(before, Take(f.sim)));
}

TEST(WeatherPresetApplyValidation, MoreThan64ForcingsFailsAndChangesNothing)
{
    Fix f;
    WeatherPreset p;
    p.forcings.Reserve(kMaxForcings + 1);
    for (uint32_t i = 0; i < kMaxForcings + 1; ++i)
    {
        PresetForcing pf;
        pf.kind = ForcingKind::PressureHold;
        pf.selector = 0;   // all
        pf.value = 0.2f;
        pf.weeks = 3;
        p.forcings.Add(pf);
    }
    ASSERT_TRUE(f.Resolve(p));
    f.StepWeeks(3);
    const Snap before = Take(f.sim);
    EXPECT_FALSE(f.Apply(p).ok);
    EXPECT_TRUE(Same(before, Take(f.sim)));
}

TEST(WeatherPresetApplyValidation, SixtyFourForcingsIsAccepted)
{
    Fix f;
    WeatherPreset p;
    p.forcings.Reserve(kMaxForcings);
    for (uint32_t i = 0; i < kMaxForcings; ++i)
    {
        PresetForcing pf;
        pf.kind = ForcingKind::PressureHold;
        pf.selector = 0;
        pf.value = 0.2f;
        pf.weeks = 3;
        p.forcings.Add(pf);
    }
    ASSERT_TRUE(f.Resolve(p));
    EXPECT_TRUE(f.Apply(p).ok);
    EXPECT_EQ(kMaxForcings, f.sim.ForcingCount());
}

TEST(WeatherPresetApplyValidation, MoreThan16CellSetsFailsAndChangesNothing)
{
    Fix f;
    std::string selectors = "\"selectors\":{";
    std::string forcings;
    for (int i = 0; i < 17; ++i)
    {
        const std::string name = "s" + std::to_string(i);
        selectors += (i ? "," : "") + std::string("\"") + name +
                     "\":{\"op\":\">=\",\"slot\":\"terrain\",\"field\":\"elevation\",\"value\":0.0}";
        forcings += (i ? "," : "") + std::string("{\"kind\":\"PressureHold\",\"where\":\"") + name + "\",\"value\":0.2,\"weeks\":3}";
    }
    selectors += "}";
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", "", forcings, selectors), p));
    const Snap before = Take(f.sim);
    EXPECT_FALSE(f.Apply(p).ok);
    EXPECT_TRUE(Same(before, Take(f.sim)));
}

TEST(WeatherPresetApplyValidation, UncommittedCaptureReturnsErrorWithoutMutating)
{
    Fix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Winter", R"({"field":"moisture","value":0.5,"where":"all"})", ""), p));
    HydrologyInputs hydro;
    InfluenceSnapshot influences;
    f.sim.Capture(f.params, Season::Spring, 0, WT::TestRegistry(), nullptr, hydro, influences);
    ASSERT_TRUE(f.sim.StepInFlight());
    const Snap before = Take(f.sim);
    const PresetResult r = f.Apply(p);
    EXPECT_FALSE(r.ok);
    EXPECT_TRUE(Same(before, Take(f.sim)));

    f.sim.Run(f.serial);
    f.sim.Commit(0);
    EXPECT_FALSE(f.sim.StepInFlight());
    EXPECT_TRUE(f.Apply(p).ok);
}

TEST(WeatherPresetApplyValidation, UnresolvableInlandDirectionFailsAndChangesNothing)
{
    Fix f;
    // An all-water world has distance 0 everywhere: no gradient, so no inland direction.
    WeatherTerrain allWater = f.coast.terrain;
    for (uint32_t i = 0; i < allWater.waterSource.Size(); ++i) allWater.waterSource[i] = WaterSource::Ocean;
    ASSERT_TRUE(f.sim.Initialise(allWater, f.params, WT::TestRegistry()));
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", "", Wind("all", "inland", 4)), p));
    const Snap before = Take(f.sim);
    const PresetResult r = f.Apply(p);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(std::string(r.error.reason.AsCStr()).find("no inland direction"), std::string::npos) << r.error.reason.AsCStr();
    EXPECT_TRUE(Same(before, Take(f.sim)));
}

namespace
{
    struct PackFile
    {
        Dia::Attribute::ParameterFile pf;
        PackFile()
        {
            using namespace Dia::Attribute::Testing;
            Dia::Attribute::ParamError err;
            const std::string text = MakeSidecarText({ SidecarFloat("lo", 0, 1, 0.2), SidecarFloat("hi", 0, 1, 0.8) },
                                                     R"([{"a":"lo","op":"<=","b":"hi"}])", "test.params");
            EXPECT_TRUE(pf.Load(text.c_str(), "t", nullptr, err)) << err.reason.AsCStr();
        }
        float Base(const char* key) const { return pf.ToJson(Dia::Attribute::JsonShape::Full)[key].asFloat(); }
    };

    Json::Value Pack(const char* body)
    {
        return ParseJson(std::string(R"({"format":"test.params","version":1,)") + body + "}");
    }
}

TEST(WeatherPresetApplyPack, ConstraintBreakingPackRejectsTheWholePresetAndChangesNothing)
{
    Fix f;
    PackFile file;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Winter", R"({"field":"moisture","value":0.5,"where":"all"})", ""), p));
    p.parameters = Pack(R"("lo":0.9,"hi":0.1)");
    f.StepWeeks(4);
    const Snap before = Take(f.sim);
    const uint64_t hashBefore = file.pf.Hash();
    const PresetResult r = f.Apply(p, &file.pf);
    EXPECT_FALSE(r.ok);
    EXPECT_TRUE(Same(before, Take(f.sim)));
    EXPECT_EQ(hashBefore, file.pf.Hash());
}

TEST(WeatherPresetApplyPack, ValidPackChangesOnlyItsKeysAndUnknownKeysAreDropped)
{
    Fix f;
    PackFile file;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Winter", "", ""), p));
    p.parameters = Pack(R"("lo":0.4,"bogus":1.0)");
    const PresetResult r = f.Apply(p, &file.pf);
    ASSERT_TRUE(r.ok);
    EXPECT_FLOAT_EQ(0.4f, file.Base("lo"));
    EXPECT_FLOAT_EQ(0.8f, file.Base("hi"));
}

TEST(WeatherPresetApplyReset, StateIsIdenticalWhetherFreshAfter20WeeksOrHoldingForcings)
{
    const std::string text = PresetText("Autumn", R"({"field":"moisture","value":0.9,"where":"ocean"})",
                                        R"({"kind":"PressureHold","where":"high","value":0.2,"weeks":6})");
    Fix fresh, aged, held;
    WeatherPreset pf, pa, ph;
    ASSERT_TRUE(fresh.Load(text, pf));
    ASSERT_TRUE(aged.Load(text, pa));
    ASSERT_TRUE(held.Load(text, ph));

    aged.StepWeeks(20);

    WeatherForcing old;
    old.kind = ForcingKind::PressureHold;
    old.cell = 3;
    old.value = 0.7f;
    old.weeksRemaining = 30;
    ASSERT_TRUE(held.sim.AddForcing(old));
    WeatherPreset pre;
    ASSERT_TRUE(held.Load(PresetText("Spring", "", Wind("ocean", "90", 0)), pre));
    ASSERT_TRUE(held.Apply(pre).ok);   // earlier preset leaves a wind forcing and a cell set behind

    const PresetResult rf = fresh.Apply(pf);
    const PresetResult ra = aged.Apply(pa);
    const PresetResult rh = held.Apply(ph);
    ASSERT_TRUE(rf.ok && ra.ok && rh.ok);
    EXPECT_EQ(Season::Autumn, rf.season);
    EXPECT_EQ(0u, fresh.sim.GetCommittedWeek());
    EXPECT_EQ(1u, fresh.sim.ForcingCount());
    EXPECT_TRUE(Same(Take(fresh.sim), Take(aged.sim)));
    EXPECT_TRUE(Same(Take(fresh.sim), Take(held.sim)));
}

TEST(WeatherPresetApplyReset, FillsApplyInOrderAndUnnamedFieldsHoldTheSeasonSeed)
{
    Fix f, reference;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer",
        R"({"field":"moisture","value":0.9,"where":"all"},{"field":"moisture","value":0.2,"where":"high"})", ""), p));
    ASSERT_TRUE(f.Apply(p).ok);
    ASSERT_TRUE(reference.sim.Reseed(Season::Summer, reference.params, WT::TestRegistry()));

    const int sel = p.selectors.FindSelector(Dia::Core::StringCRC("high"));
    ASSERT_GE(sel, 0);
    const uint32_t* high = p.selectors.ResolvedCells(sel);
    const uint32_t highCount = p.selectors.ResolvedCount(sel);
    ASSERT_GT(highCount, 0u);
    std::vector<uint8_t> isHigh(f.N(), 0);
    for (uint32_t i = 0; i < highCount; ++i) isHigh[high[i]] = 1;
    const WeatherFields& got = f.sim.Fields();
    const WeatherFields& seed = reference.sim.Fields();
    for (uint32_t c = 0; c < f.N(); ++c)
    {
        EXPECT_FLOAT_EQ(isHigh[c] ? 0.2f : 0.9f, got.moisture[c]) << c;
        EXPECT_EQ(seed.temperature[c], got.temperature[c]) << c;
        EXPECT_EQ(seed.pressure[c], got.pressure[c]) << c;
        EXPECT_EQ(seed.snowPack[c], got.snowPack[c]) << c;
    }
}

TEST(WeatherPresetApplyReset, AppliedTwiceIsIdentical)
{
    Fix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Winter", R"({"field":"snowPack","value":0.6,"where":"high"})",
                                  R"({"kind":"Rain","where":"ocean","value":0.4,"weeks":4},)" + Wind("high", "180", 0)), p));
    ASSERT_TRUE(f.Apply(p).ok);
    const Snap first = Take(f.sim);
    ASSERT_TRUE(f.Apply(p).ok);
    EXPECT_TRUE(Same(first, Take(f.sim)));
    EXPECT_EQ(2u, f.sim.CellSetCount());
}

TEST(WeatherPresetApplyForcings, WindOverrideCoversExactlyItsSelectorCellsAndMapsValues)
{
    Fix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", "", Wind("high", "270", 0, 0.7)), p));
    ASSERT_TRUE(f.Apply(p).ok);
    ASSERT_EQ(1u, f.sim.ForcingCount());
    const WeatherForcing& wf = f.sim.LiveForcings()[0u];
    EXPECT_EQ(ForcingKind::WindOverride, wf.kind);
    EXPECT_NEAR(1.5f * kPiF, wf.value, 1e-4f);
    EXPECT_FLOAT_EQ(0.7f, wf.value2);
    EXPECT_EQ(0u, wf.weeksRemaining);
    ASSERT_NE(kNoCellSet, wf.cellSet);
    const int sel = p.selectors.FindSelector(Dia::Core::StringCRC("high"));
    ASSERT_GE(sel, 0);
    const uint32_t count = p.selectors.ResolvedCount(sel);
    ASSERT_EQ(count, f.sim.LiveCellSets().counts[wf.cellSet]);
    for (uint32_t i = 0; i < count; ++i)
        EXPECT_EQ(p.selectors.ResolvedCells(sel)[i], f.sim.LiveCellSets().cells[wf.cellSet * f.N() + i]);
}

TEST(WeatherPresetApplyForcings, UntilClearedOutlives52WeeksAndTimedForcingsExpire)
{
    Fix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", "",
        Wind("high", "270", 0) + "," + Wind("ocean", "90", 3) + R"(,{"kind":"Rain","where":"ocean","value":0.4,"weeks":3})"), p));
    ASSERT_TRUE(f.Apply(p).ok);
    ASSERT_EQ(3u, f.sim.ForcingCount());
    f.StepWeeks(3);
    EXPECT_EQ(1u, f.sim.ForcingCount());   // both timed forcings gone, wind override included
    f.StepWeeks(52, 3);
    EXPECT_EQ(1u, f.sim.ForcingCount());
    EXPECT_EQ(0u, f.sim.LiveForcings()[0u].weeksRemaining);
}

TEST(WeatherPresetApplyForcings, InlandAndSeawardResolveToTheInlandDirectionAndItsOpposite)
{
    Fix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", "", Wind("high", "inland", 0) + "," + Wind("high", "seaward", 0)), p));
    ASSERT_TRUE(f.Apply(p).ok);

    std::vector<uint8_t> water(f.N(), 0);
    for (uint32_t c = 0; c < f.N(); ++c) water[c] = f.coast.terrain.waterSource[c] != WaterSource::None ? 1 : 0;
    const int sel = p.selectors.FindSelector(Dia::Core::StringCRC("high"));
    uint8_t inland = 99, seaward = 99;
    ASSERT_TRUE(ResolveInlandDirectionFromWater(f.topo, water.data(), p.selectors.ResolvedCells(sel),
                                                p.selectors.ResolvedCount(sel), InlandKind::Inland, inland));
    ASSERT_TRUE(ResolveInlandDirectionFromWater(f.topo, water.data(), p.selectors.ResolvedCells(sel),
                                                p.selectors.ResolvedCount(sel), InlandKind::Seaward, seaward));
    ASSERT_EQ(2u, f.sim.ForcingCount());
    EXPECT_NEAR((30.0f + 60.0f * inland) * kPiF / 180.0f, f.sim.LiveForcings()[0u].value, 1e-4f);
    EXPECT_NEAR((30.0f + 60.0f * seaward) * kPiF / 180.0f, f.sim.LiveForcings()[1u].value, 1e-4f);
}

// ---- Row 21: edge cases and AC 20 timing ----
#include <chrono>
#include <cstdio>

namespace
{
    std::string CellBandSelector(const char* name, float elevation, float latitude)
    {
        auto band = [](const char* field, float v)
        {
            return std::string("{\"op\":\"and\",\"conditions\":[{\"op\":\">=\",\"slot\":\"terrain\",\"field\":\"") + field +
                   "\",\"value\":" + std::to_string(v - 0.0005f) + "},{\"op\":\"<=\",\"slot\":\"terrain\",\"field\":\"" + field +
                   "\",\"value\":" + std::to_string(v + 0.0005f) + "}]}";
        };
        return std::string("\"selectors\":{\"") + name + "\":{\"op\":\"and\",\"conditions\":[" + band("elevation", elevation) +
               "," + band("latitude", latitude) + "]}}";
    }

    void FillAll(WeatherPreset& p, float moisture, ForcingKind kind)
    {
        p.fills.Reserve(1);
        PresetFill fill;
        fill.field = WeatherField::Moisture;
        fill.value = moisture;
        fill.selector = 0;
        p.fills.Add(fill);
        p.forcings.Reserve(1);
        PresetForcing pf;
        pf.kind = kind;
        pf.selector = 0;
        pf.value = 0.3f;
        pf.weeks = 3;
        p.forcings.Add(pf);
    }
}

TEST(WeatherPresetApplyEdges, SelectorMatchingEveryCellFillsAndForcesEveryCell)
{
    Fix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", R"({"field":"moisture","value":0.33,"where":"all"})",
                                  R"({"kind":"PressureHold","where":"all","value":0.3,"weeks":3})"), p));
    ASSERT_TRUE(f.Apply(p).ok);
    for (uint32_t c = 0; c < f.N(); ++c) ASSERT_FLOAT_EQ(0.33f, f.sim.Fields().moisture[c]) << c;
    ASSERT_EQ(1u, f.sim.CellSetCount());
    EXPECT_EQ(f.N(), f.sim.LiveCellSets().counts[0]);
}

TEST(WeatherPresetApplyEdges, SelectorMatchingOneCellTouchesOnlyThatCell)
{
    Fix f, reference;
    const uint32_t cell = 7 * 40 + f.coast.ridgeColumn;
    const std::string selectors = CellBandSelector("one", f.coast.terrain.elevation[cell], f.coast.terrain.latitude[cell]);
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", R"({"field":"moisture","value":0.91,"where":"one"})",
                                  R"({"kind":"PressureHold","where":"one","value":0.3,"weeks":3})", selectors), p));
    const int sel = p.selectors.FindSelector(Dia::Core::StringCRC("one"));
    ASSERT_GE(sel, 0);
    ASSERT_EQ(1u, p.selectors.ResolvedCount(sel));
    ASSERT_EQ(cell, p.selectors.ResolvedCells(sel)[0]);
    ASSERT_TRUE(f.Apply(p).ok);
    ASSERT_TRUE(reference.sim.Reseed(Season::Summer, reference.params, WT::TestRegistry()));
    for (uint32_t c = 0; c < f.N(); ++c)
        ASSERT_FLOAT_EQ(c == cell ? 0.91f : reference.sim.Fields().moisture[c], f.sim.Fields().moisture[c]) << c;
    ASSERT_EQ(1u, f.sim.CellSetCount());
    EXPECT_EQ(1u, f.sim.LiveCellSets().counts[0]);
}

TEST(WeatherPresetApplyEdges, PresetWithNoFillsAndNoForcingsIsJustTheSeasonSeed)
{
    Fix f, reference;
    f.StepWeeks(6);
    WeatherForcing old;
    old.kind = ForcingKind::PressureHold;
    old.cell = 2;
    old.value = 0.6f;
    old.weeksRemaining = 20;
    ASSERT_TRUE(f.sim.AddForcing(old));
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Winter", "", ""), p));
    const PresetResult r = f.Apply(p);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(Season::Winter, r.season);
    ASSERT_TRUE(reference.sim.Reseed(Season::Winter, reference.params, WT::TestRegistry()));
    EXPECT_TRUE(WT::SameFields(reference.sim.Fields(), f.sim.Fields()));
    EXPECT_EQ(0u, f.sim.ForcingCount());
    EXPECT_EQ(0u, f.sim.CellSetCount());
    EXPECT_EQ(0u, f.sim.GetCommittedWeek());
}

TEST(WeatherPresetApplyEdges, NoForcingsClearsEarlierForcingsAndCellSets)
{
    Fix f;
    WeatherPreset first, second;
    ASSERT_TRUE(f.Load(PresetText("Summer", "", Wind("high", "270", 0) + "," + Wind("ocean", "90", 0)), first));
    ASSERT_TRUE(f.Apply(first).ok);
    ASSERT_EQ(2u, f.sim.ForcingCount());
    ASSERT_EQ(2u, f.sim.CellSetCount());
    ASSERT_TRUE(f.Load(PresetText("Summer", R"({"field":"moisture","value":0.4,"where":"all"})", ""), second));
    ASSERT_TRUE(f.Apply(second).ok);
    EXPECT_EQ(0u, f.sim.ForcingCount());
    EXPECT_EQ(0u, f.sim.CellSetCount());
}

TEST(WeatherPresetApplyEdges, SameFieldFilledTwiceOnTheSameSelectorLastFillWins)
{
    Fix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", R"({"field":"moisture","value":0.1,"where":"high"},{"field":"moisture","value":0.7,"where":"high"})", ""), p));
    ASSERT_TRUE(f.Apply(p).ok);
    const int sel = p.selectors.FindSelector(Dia::Core::StringCRC("high"));
    ASSERT_GE(sel, 0);
    ASSERT_GT(p.selectors.ResolvedCount(sel), 0u);
    for (uint32_t i = 0; i < p.selectors.ResolvedCount(sel); ++i)
        EXPECT_FLOAT_EQ(0.7f, f.sim.Fields().moisture[p.selectors.ResolvedCells(sel)[i]]);
}

TEST(WeatherPresetApplyEdges, TwoForcingSelectorsWithIdenticalCellsRegisterTwoSets)
{
    Fix f;
    const std::string selectors =
        R"("selectors":{"a":{"op":">=","slot":"terrain","field":"elevation","value":0.0},)"
        R"("b":{"op":">=","slot":"terrain","field":"elevation","value":0.0}})";
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", "",
        R"({"kind":"PressureHold","where":"a","value":0.3,"weeks":3},{"kind":"Rain","where":"b","value":0.4,"weeks":3})", selectors), p));
    ASSERT_TRUE(f.Apply(p).ok);
    ASSERT_EQ(2u, f.sim.CellSetCount());
    EXPECT_EQ(f.N(), f.sim.LiveCellSets().counts[0]);
    EXPECT_EQ(f.N(), f.sim.LiveCellSets().counts[1]);
    EXPECT_NE(f.sim.LiveForcings()[0u].cellSet, f.sim.LiveForcings()[1u].cellSet);
}

TEST(WeatherPresetApplyEdges, OneCellWideTerrainAppliesAndSteps)
{
    WT::HexTerrainOptions opt;
    opt.waterColumns = 1;
    WeatherTerrain t = WT::MakeHexTerrain(1, 6, opt);   // all water; make only row 0 water
    for (uint32_t i = 1; i < 6; ++i) t.waterSource[i] = WaterSource::None;
    const WeatherParameters params = WT::MakeTestParams();
    WeatherSimulation sim;
    ASSERT_TRUE(sim.Initialise(t, params, WT::TestRegistry()));

    WeatherPreset p;
    FillAll(p, 0.5f, ForcingKind::PressureHold);
    p.season = Season::Summer;
    Draoi::HexWorld::WorldCellFields fields;
    Draoi::HexWorld::SelectorError se;
    ASSERT_TRUE(p.selectors.Resolve(fields, Dia::Geometry2D::HexTopology(1, 6), se)) << se.reason.AsCStr();
    ASSERT_TRUE(ApplyPreset(sim, p, params, WT::TestRegistry(), p.selectors).ok);
    for (uint32_t c = 0; c < 6; ++c) EXPECT_FLOAT_EQ(0.5f, sim.Fields().moisture[c]);
    EXPECT_EQ(1u, sim.ForcingCount());

    Dia::ParallelExecutor::SerialExecutor serial;
    HydrologyInputs hydro;
    InfluenceSnapshot influences;
    for (uint32_t w = 0; w < 4; ++w)
        sim.Step(params, Season::Summer, w, WT::TestRegistry(), nullptr, hydro, influences, serial);
    for (uint32_t c = 0; c < 6; ++c) EXPECT_TRUE(std::isfinite(sim.Fields().moisture[c])) << c;
}

TEST(WeatherPresetApplyEdges, PresetReplacesASimulationHoldingSixtyThreeOrSixtyFourForcings)
{
    for (uint32_t held : { 63u, 64u })
    {
        SCOPED_TRACE(held);
        Fix f;
        for (uint32_t i = 0; i < held; ++i)
        {
            WeatherForcing old;
            old.kind = ForcingKind::PressureHold;
            old.cell = i;
            old.value = 0.5f;
            old.weeksRemaining = 30;
            ASSERT_TRUE(f.sim.AddForcing(old));
        }
        ASSERT_EQ(held, f.sim.ForcingCount());
        WeatherPreset p;
        ASSERT_TRUE(f.Load(PresetText("Summer", "", Wind("high", "270", 0) + "," + Wind("ocean", "90", 4)), p));
        ASSERT_TRUE(f.Apply(p).ok);
        EXPECT_EQ(2u, f.sim.ForcingCount());   // the apply clears first, so the held count never counts against the cap
    }
}

TEST(WeatherPresetApplyEdges, InlandDirectionWithWaterInOneCornerOnlyMatchesTheHelper)
{
    Fix f;
    WeatherTerrain corner = f.coast.terrain;
    for (uint32_t i = 0; i < corner.waterSource.Size(); ++i) corner.waterSource[i] = i == 0 ? WaterSource::Ocean : WaterSource::None;
    ASSERT_TRUE(f.sim.Initialise(corner, f.params, WT::TestRegistry()));
    WeatherPreset p;
    ASSERT_TRUE(f.Load(PresetText("Summer", "", Wind("all", "inland", 4)), p));
    ASSERT_TRUE(f.Apply(p).ok);

    std::vector<uint8_t> water(f.N(), 0);
    water[0] = 1;
    uint8_t dir = 99;
    ASSERT_TRUE(ResolveInlandDirectionFromWater(f.topo, water.data(), p.selectors.ResolvedCells(0), p.selectors.ResolvedCount(0),
                                                InlandKind::Inland, dir));
    ASSERT_EQ(1u, f.sim.ForcingCount());
    EXPECT_NEAR((30.0f + 60.0f * dir) * kPiF / 180.0f, f.sim.LiveForcings()[0u].value, 1e-4f);
}

// AC 20: ApplyPreset at Large (104 x 64 = 6,656 cells). Reported, never asserted: Debug is not the 5 ms Release target.
TEST(WeatherPresetApply, ApplyAtLargeTimingReported)
{
    constexpr uint32_t W = 104, H = 64;
    WT::CoastRange coast = WT::MakeCoastRange(W, H);
    const WeatherParameters params = WT::MakeTestParams();
    WeatherSimulation sim;
    ASSERT_TRUE(sim.Initialise(coast.terrain, params, WT::TestRegistry()));
    const Dia::Geometry2D::HexTopology topo(W, H);

    const std::string text = PresetText("Autumn",
        R"({"field":"moisture","value":0.8,"where":"ocean"},{"field":"snowPack","value":0.0,"where":"all"})",
        R"({"kind":"PressureHold","where":"high","value":0.2,"weeks":6},)" + Wind("high", "inland", 6));
    WeatherPreset p;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(ParseJson(text), *coast.fields, p, err)) << err.reason.AsCStr();

    using Clock = std::chrono::steady_clock;
    constexpr int kRuns = 5;
    double resolveMs = 0.0, applyMs = 0.0;
    for (int i = 0; i < kRuns; ++i)
    {
        SelectorError se;
        const auto t0 = Clock::now();
        ASSERT_TRUE(p.selectors.Resolve(*coast.fields, topo, se)) << se.reason.AsCStr();
        const auto t1 = Clock::now();
        const PresetResult r = ApplyPreset(sim, p, params, WT::TestRegistry(), p.selectors);
        const auto t2 = Clock::now();
        ASSERT_TRUE(r.ok) << r.error.reason.AsCStr();
        resolveMs += std::chrono::duration<double, std::milli>(t1 - t0).count() / kRuns;
        applyMs += std::chrono::duration<double, std::milli>(t2 - t1).count() / kRuns;
    }
    std::printf("[ TIMING  ] ApplyPreset on %ux%u (%u cells), Debug: apply %.3f ms avg of %d, selector resolve %.3f ms avg (target < 5 ms Release, not gated)\n",
                W, H, W * H, applyMs, kRuns, resolveMs);
}

// ---- Climate block (presets row 10a, climate-cycles AC 32/33) ----
namespace
{
    std::string ClimatePresetText(const std::string& climate)
    {
        std::string text = PresetText("Spring", "", "");
        text.pop_back();   // the closing brace
        return text + (climate.empty() ? "" : ",\"climate\":" + climate) + "}";
    }

    struct ClimateFix : Fix
    {
        ClimateCycles cycles;
        ClimateFix()
        {
            EXPECT_TRUE(cycles.Initialise(DefaultCycles(), coast.terrain, ClimateStartSpec(), 1));
        }
        ClimatePhaseState State(const char* id) const
        {
            for (uint32_t i = 0; i < cycles.GetCycleCount(); ++i)
                if (cycles.GetPhaseState(i).id == Dia::Core::StringCRC(id)) return cycles.GetPhaseState(i);
            ADD_FAILURE() << id;
            return ClimatePhaseState();
        }
        PresetResult ApplyWith(const WeatherPreset& p, bool validateOnly = false)
        {
            return ApplyPreset(sim, p, params, WT::TestRegistry(), p.selectors, nullptr, nullptr, &cycles, nullptr, validateOnly);
        }
    };
}

// AC 32: a preset without the block leaves every cycle disabled, whatever ran before.
TEST(WeatherPresetApplyClimate, PresetWithoutBlockDisablesEveryCycle)
{
    ClimateFix f;
    ASSERT_TRUE(f.cycles.Pin(Dia::Core::StringCRC("oscillation_4y"), 100));
    ASSERT_TRUE(f.State("oscillation_4y").enabled);
    ASSERT_TRUE(f.State("ice_age_40y").enabled);
    WeatherPreset p;
    ASSERT_TRUE(f.Load(ClimatePresetText(""), p));
    ASSERT_TRUE(f.ApplyWith(p).ok);
    EXPECT_FALSE(f.State("oscillation_4y").enabled);
    EXPECT_FALSE(f.State("ice_age_40y").enabled);
    ClimateOffsets offsets;
    offsets.Resize(f.cycles.GetCellCount());
    f.cycles.Evaluate(10, offsets);
    EXPECT_FALSE(offsets.active);
}

// AC 33: the block enables and pins as written; the pinned wave is the same on every day.
TEST(WeatherPresetApplyClimate, BlockEnablesAndPinsAsWritten)
{
    ClimateFix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(ClimatePresetText(R"({"cycles":{"oscillation_4y":{"enabled":false},"ice_age_40y":{"pinned_phase_days":3640}}})"), p));
    ASSERT_TRUE(f.ApplyWith(p).ok);
    EXPECT_FALSE(f.State("oscillation_4y").enabled);
    EXPECT_TRUE(f.State("ice_age_40y").enabled);
    EXPECT_TRUE(f.State("ice_age_40y").pinned);
    EXPECT_EQ(3640u, f.State("ice_age_40y").pinnedPhaseDays);
    // ice_age_40y has period 14560: pin 3640 is u = 0.25 on every day.
    EXPECT_DOUBLE_EQ(f.cycles.WaveAt(1, 0), f.cycles.WaveAt(1, 5000));
}

TEST(WeatherPresetApplyClimate, ListedCycleWithoutPinIsUnpinned)
{
    ClimateFix f;
    ASSERT_TRUE(f.cycles.Pin(Dia::Core::StringCRC("ice_age_40y"), 3640));
    WeatherPreset p;
    ASSERT_TRUE(f.Load(ClimatePresetText(R"({"cycles":{"ice_age_40y":{}}})"), p));
    ASSERT_TRUE(f.ApplyWith(p).ok);
    EXPECT_TRUE(f.State("ice_age_40y").enabled);
    EXPECT_FALSE(f.State("ice_age_40y").pinned);
    EXPECT_FALSE(f.State("oscillation_4y").enabled);
}

TEST(WeatherPresetApplyClimate, UnknownCycleIdFailsNamingItAndChangesNothing)
{
    ClimateFix f;
    f.StepWeeks(3);
    WeatherPreset p;
    ASSERT_TRUE(f.Load(ClimatePresetText(R"({"cycles":{"ice_age_40y":{"pinned_phase_days":10},"nope":{}}})"), p));
    const Snap before = Take(f.sim);
    for (bool validateOnly : { true, false })
    {
        const PresetResult r = f.ApplyWith(p, validateOnly);
        EXPECT_FALSE(r.ok);
        EXPECT_NE(std::string(r.error.key.AsCStr()).find("nope"), std::string::npos) << r.error.key.AsCStr();
        EXPECT_TRUE(Same(before, Take(f.sim)));
        EXPECT_TRUE(f.State("oscillation_4y").enabled);
        EXPECT_TRUE(f.State("ice_age_40y").enabled);
        EXPECT_FALSE(f.State("ice_age_40y").pinned);
    }
}

TEST(WeatherPresetApplyClimate, ValidateOnlyDoesNotTouchTheCycles)
{
    ClimateFix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(ClimatePresetText(""), p));
    ASSERT_TRUE(f.ApplyWith(p, true).ok);
    EXPECT_TRUE(f.State("oscillation_4y").enabled);
    EXPECT_TRUE(f.State("ice_age_40y").enabled);
}

TEST(WeatherPresetApplyClimate, NullClimateBehavesAsBefore)
{
    ClimateFix f;
    WeatherPreset p;
    ASSERT_TRUE(f.Load(ClimatePresetText(R"({"cycles":{"nope":{}}})"), p));
    EXPECT_TRUE(f.Apply(p).ok);
    EXPECT_TRUE(f.State("oscillation_4y").enabled);
}
