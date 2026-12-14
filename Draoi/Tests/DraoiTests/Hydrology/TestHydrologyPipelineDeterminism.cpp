// Hydrology pipeline: determinism and reproducibility tests (water-pipeline task 23; ACs 1 and 25).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/water-pipeline.md
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyPipeline.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestAccess.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestExecutors.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace HT = Draoi::HexWorld::Hydrology::Testing;
    namespace T = Draoi::HexWorld::Testing;

    constexpr double kTwoPi = 6.283185307179586;

    // ---- grids (same recipes as TestHydrologyPipelineConservation.cpp) ----------------------------------------------
    HydrologyTerrain AllLand(HydrologyTerrain t)
    {
        const BiomeIndex land = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
        for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = land;
        return t;
    }
    void SetOcean(HydrologyTerrain& t, uint32_t cell) { t.biome[cell] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean); }
    uint32_t At(const HydrologyTerrain& t, uint32_t x, uint32_t y) { return TestGridDetail::Idx(t, x, y); }

    HydrologyTerrain MakeChainGrid()
    {
        HydrologyTerrain t = AllLand(MakeLongChain(40, 0.5f));
        SetOcean(t, At(t, 0, 39));
        return t;
    }
    HydrologyTerrain MakeBasinChainGrid()
    {
        HydrologyTerrain t = AllLand(MakeBasinChain3());
        SetOcean(t, At(t, 1, 7));
        return t;
    }
    HydrologyTerrain MakeFloodplainGrid()
    {
        HydrologyTerrain t = AllLand(MakeFloodplain());
        SetOcean(t, At(t, 9, 7));
        SetOcean(t, At(t, 0, 0));
        return t;
    }
    // Confluence (outlet Ocean) + a lake with an Ocean-bound spill river on x = 8 + a dry basin on x = 1.
    HydrologyTerrain MakeConfluenceAndLakesGrid()
    {
        using namespace TestGridDetail;
        HydrologyTerrain t = MakeConfluence();
        const float lakeBeds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
        AddColumnBasin(t, 8, 1, 4, lakeBeds, 9.0f, true);
        AddColumnBasin(t, 1, 1, 4, lakeBeds, 9.0f, false);
        for (uint32_t y : { 5u, 6u })
        {
            t.isRiver[Idx(t, 8, y)] = 1;
            t.flowDirection[Idx(t, 8, y)] = 4;
        }
        t.isRiver[Idx(t, 1, 5)] = 1;
        t.flowDirection[Idx(t, 1, 5)] = 4;
        t.elevation[Idx(t, 8, 7)] = t.bedElevation[Idx(t, 8, 7)] = 8.0f;
        t = AllLand(t);
        SetOcean(t, At(t, 8, 7));
        const Dia::Geometry2D::HexTopology topo(t.width, t.height);
        SetOcean(t, topo.NeighbourAt(At(t, 4, 4), 4));
        return t;
    }
    HydrologyTerrain MakeSmallWorldGrid()
    {
        HydrologyTerrain t = MakeSmallWorld();
        const BiomeRegistry& reg = T::ShippedBiomeRegistry();
        std::vector<BiomeIndex> land;
        for (uint32_t b = 0; b < reg.Count(); ++b)
            if (b != reg.Role(BiomeRole::Ocean) && b != reg.Role(BiomeRole::Lake)) land.push_back(static_cast<BiomeIndex>(b));
        for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = land[(c * 7u + c / t.width) % land.size()];
        for (uint32_t x = 0; x < t.width; ++x) SetOcean(t, At(t, x, t.height - 1));
        return t;
    }

    // ---- scripted input with every input array and every pass active --------------------------------------------------
    struct Script
    {
        std::vector<float> rain, temp, snow, glacier, extra, gwi, etMult, draw;
        uint32_t width, highRows;
        Script(uint32_t n, uint32_t w, uint32_t highRowCount)
            : rain(n), temp(n), snow(n), glacier(n), extra(n), gwi(n), etMult(n), draw(n), width(w), highRows(highRowCount) {}

        std::vector<float>* Arrays[8] = { &rain, &temp, &snow, &glacier, &extra, &gwi, &etMult, &draw };

        // Overwrites every input array with garbage (NaN / huge / negative infinity).
        void Poison(uint32_t salt = 0)
        {
            const float junk[4] = { std::numeric_limits<float>::quiet_NaN(), 3.0e38f, -std::numeric_limits<float>::infinity(), -1.0e30f };
            for (uint32_t a = 0; a < 8; ++a)
                for (uint32_t c = 0; c < Arrays[a]->size(); ++c) (*Arrays[a])[c] = junk[(a + c + salt) & 3u];
        }

        WaterInput Week(uint32_t w)
        {
            const uint32_t n = static_cast<uint32_t>(rain.size());
            const double year = static_cast<double>(w) / 52.0;
            const double yearPhase = kTwoPi * static_cast<double>(w % 52u) / 52.0;
            const double c4 = std::sin(kTwoPi * year / 4.0), c40 = std::sin(kTwoPi * year / 40.0);
            const bool drought = (w / 52u) % 9u == 5u;
            const double wet = std::max(0.0, (0.6 + 0.4 * std::sin(yearPhase)) * (1.0 + 0.5 * c4) * (1.0 + 0.4 * c40)) * (drought ? 0.03 : 1.0);
            const double season = 0.5 - 0.35 * std::cos(yearPhase) + 0.08 * c4 + 0.08 * c40;
            for (uint32_t c = 0; c < n; ++c)
            {
                const bool high = (c / width) < highRows;
                const double tc = std::min(1.0, std::max(0.0, season - (high ? 0.25 : 0.0) + 0.05 * (static_cast<double>(c % 3u) - 1.0)));
                temp[c] = static_cast<float>(tc);
                rain[c] = static_cast<float>(static_cast<double>((c * 37u + w * 13u) % 17u) / 17.0 * 0.9 * wet);
                snow[c] = tc < 0.25 ? 0.2f * static_cast<float>((c * 11u + w) % 5u) / 4.0f : 0.0f;
                glacier[c] = (high && tc < 0.2 && (c + w) % 4u == 0u) ? 0.05f : 0.0f;
                extra[c] = 0.0f;
                if (c % 7u == 0u && w % 4u == 0u) extra[c] = 0.3f;
                if (c % 13u == 0u && w % 3u == 0u) extra[c] = -0.2f;
                gwi[c] = 0.0f;
                if (c % 5u == 0u && w % 2u == 0u) gwi[c] = 0.03f;
                if (c % 9u == 0u && w % 2u == 1u) gwi[c] = -0.1f;
                etMult[c] = 0.5f + 0.25f * static_cast<float>((c + w) % 5u);
                draw[c] = (c % 6u == 0u) ? 0.08f : 0.0f;
            }
            return Input();
        }

        WaterInput Input() const
        {
            WaterInput in;
            in.waterToGround = rain.data();
            in.temperature = temp.data();
            in.snowPack = snow.data();
            in.glacierInput = glacier.data();
            in.extraWater = extra.data();
            in.groundWaterInfluence = gwi.data();
            in.sinks.etMultiplier = etMult.data();
            in.sinks.draw = draw.data();
            return in;
        }
    };

    WaterInput WithWeek(WaterInput in, uint32_t w)
    {
        in.week = static_cast<uint8_t>(w % 52u);
        return in;
    }

    // ---- comparison helpers --------------------------------------------------------------------------------------------
    template <class A>
    bool SameArray(const A& a, const A& b)
    {
        if (a.Size() != b.Size()) return false;
        return a.Size() == 0 || std::memcmp(&a[0u], &b[0u], a.Size() * sizeof(a[0u])) == 0;
    }

#define DIA_HYD_SAME(field) if (!SameArray(a.field, b.field)) { *firstBad = #field; return false; }
    bool SameFields(const HydrologyFields& a, const HydrologyFields& b, const char** firstBad)
    {
        DIA_HYD_SAME(surfaceWater) DIA_HYD_SAME(soilMoisture) DIA_HYD_SAME(groundWater) DIA_HYD_SAME(riverStore)
        DIA_HYD_SAME(riverFlow) DIA_HYD_SAME(meanFlow) DIA_HYD_SAME(ice) DIA_HYD_SAME(glacier) DIA_HYD_SAME(openWater)
        DIA_HYD_SAME(inundatedWeeks) DIA_HYD_SAME(exposedWeeks) DIA_HYD_SAME(snowYears) DIA_HYD_SAME(lowFlowWeeks)
        DIA_HYD_SAME(glacierWeeks) DIA_HYD_SAME(glacierFreeWeeks) DIA_HYD_SAME(glacierEligible) DIA_HYD_SAME(flooded)
        DIA_HYD_SAME(passability)
        return true;
    }
    bool SameBasins(const BasinState& a, const BasinState& b, const char** firstBad)
    {
        DIA_HYD_SAME(volume) DIA_HYD_SAME(iceFraction) DIA_HYD_SAME(level)
        return true;
    }
#undef DIA_HYD_SAME

    // True when sims a and b hold bit-identical committed fields, basin state, inundation and totals.
    bool SameSim(const HydrologySimulation& a, const HydrologySimulation& b, std::string& why)
    {
        const char* bad = "";
        if (!SameFields(a.Fields(), b.Fields(), &bad)) { why = std::string("field ") + bad; return false; }
        if (!SameBasins(a.Basins(), b.Basins(), &bad)) { why = std::string("basin ") + bad; return false; }
        if (!SameArray(a.Inundated(), b.Inundated())) { why = "inundated"; return false; }
        if (!SameArray(a.InundatedCounts(), b.InundatedCounts())) { why = "inundatedCounts"; return false; }
        if (std::memcmp(&a.LastTotals(), &b.LastTotals(), sizeof(WaterTotals)) != 0) { why = "totals"; return false; }
        return true;
    }

    struct Rig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        bool Init(const HydrologyTerrain& t) { return sim.Initialise(t, params, T::ShippedBiomeRegistry(), err); }
    };

    uint32_t HighRowsFor(const HydrologyTerrain& t) { return std::max(1u, static_cast<uint32_t>(t.height) / 4u); }

    // ---- allocation snapshot -------------------------------------------------------------------------------------------
    using PtrCap = std::pair<const void*, uint32_t>;

    template <class A>
    PtrCap Pc(const A& a) { return PtrCap(a.Size() ? static_cast<const void*>(&a[0u]) : nullptr, a.Capacity()); }

    // Committed and working sets swap at the end of Step, so each committed/working pair is recorded as a sorted pair.
    template <class A>
    void AddPair(std::vector<PtrCap>& out, const A& x, const A& y)
    {
        PtrCap a = Pc(x), b = Pc(y);
        if (std::less<const void*>()(b.first, a.first)) std::swap(a, b);
        out.push_back(a);
        out.push_back(b);
    }
    template <class A>
    void AddOne(std::vector<PtrCap>& out, const A& x) { out.push_back(Pc(x)); }

    std::vector<PtrCap> AllocSnapshot(const HydrologySimulation& sim)
    {
        const HydrologyFields& f = sim.Fields();
        const HydrologyFields& g = HT::SimulationAccess::WorkFields(sim);
        const BasinState& bf = sim.Basins();
        const BasinState& bg = HT::SimulationAccess::WorkBasins(sim);
        std::vector<PtrCap> s;
#define DIA_HYD_PAIR(field) AddPair(s, f.field, g.field);
        DIA_HYD_PAIR(surfaceWater) DIA_HYD_PAIR(soilMoisture) DIA_HYD_PAIR(groundWater) DIA_HYD_PAIR(riverStore)
        DIA_HYD_PAIR(riverFlow) DIA_HYD_PAIR(meanFlow) DIA_HYD_PAIR(ice) DIA_HYD_PAIR(glacier) DIA_HYD_PAIR(openWater)
        DIA_HYD_PAIR(inundatedWeeks) DIA_HYD_PAIR(exposedWeeks) DIA_HYD_PAIR(snowYears) DIA_HYD_PAIR(lowFlowWeeks)
        DIA_HYD_PAIR(glacierWeeks) DIA_HYD_PAIR(glacierFreeWeeks) DIA_HYD_PAIR(glacierEligible) DIA_HYD_PAIR(flooded)
        DIA_HYD_PAIR(passability)
        AddPair(s, bf.volume, bg.volume);
        AddPair(s, bf.iceFraction, bg.iceFraction);
        AddPair(s, bf.level, bg.level);
#undef DIA_HYD_PAIR
        const CascadeScratch& c = HT::SimulationAccess::Cascade(sim);
        AddOne(s, c.inflow); AddOne(s, c.chunkSeaOut); AddOne(s, c.chunkEvapOut); AddOne(s, c.chunkMakeup);
        AddOne(s, c.basinDirect); AddOne(s, c.cellDirect); AddOne(s, c.chunkAcc); AddOne(s, c.riverCells);
        const RoutingTrees& t = HT::SimulationAccess::Trees(sim);
        AddOne(s, t.treeFirst); AddOne(s, t.treeNodes); AddOne(s, t.treeOfNode); AddOne(s, t.chunkFirst);
        AddOne(s, HT::SimulationAccess::ReleaseRate(sim));
        AddOne(s, sim.Inundated());
        AddOne(s, sim.InundatedCounts());
        AddOne(s, sim.EffectiveSoilCapacity());
        AddOne(s, sim.FlowDirection());
        AddOne(s, sim.Downstream());
        AddOne(s, sim.TopologicalOrder());
        AddOne(s, sim.WorkingBasins());
        AddOne(s, sim.BasinPitCells());
        return s;
    }

    struct NamedGrid { const char* name; HydrologyTerrain t; uint32_t weeks; };

    std::vector<NamedGrid> MatrixGrids()
    {
        std::vector<NamedGrid> g;
        g.push_back({ "chain", MakeChainGrid(), 104 });
        g.push_back({ "basin-chain", MakeBasinChainGrid(), 104 });
        g.push_back({ "floodplain", MakeFloodplainGrid(), 104 });
        g.push_back({ "confluence+lakes", MakeConfluenceAndLakesGrid(), 104 });
        g.push_back({ "small world", MakeSmallWorldGrid(), 26 });
        return g;
    }
}

// AC 1 purity: Step reads only WaterInput, the committed fields and the parameters. The input arrays are overwritten with
// NaN / huge garbage right after each call; the next week gets fresh valid arrays. The result is bit-identical to a run
// whose arrays were never poisoned, over 52 weeks.
TEST(HydrologyPipelinePurity, PoisoningInputArraysAfterEachStepChangesNothing)
{
    for (const NamedGrid& g : MatrixGrids())
    {
        Rig clean, poisoned;
        ASSERT_TRUE(clean.Init(g.t)) << clean.err.AsCStr();
        ASSERT_TRUE(poisoned.Init(g.t)) << poisoned.err.AsCStr();
        Script a(g.t.biome.Size(), g.t.width, HighRowsFor(g.t));
        Script b(g.t.biome.Size(), g.t.width, HighRowsFor(g.t));
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t w = 0; w < 52; ++w)
        {
            clean.sim.Step(clean.params, WithWeek(a.Week(w), w), ex);
            poisoned.sim.Step(poisoned.params, WithWeek(b.Week(w), w), ex);
            b.Poison(w);
            std::string why;
            ASSERT_TRUE(SameSim(clean.sim, poisoned.sim, why)) << g.name << " week " << w << ": " << why;
        }
    }
}

// Step keeps no pointer to the caller's arrays: each week is fed from a different buffer set (the previous one poisoned),
// and a second sim fed the same valid values from stable arrays matches it bit for bit.
TEST(HydrologyPipelinePurity, NoInputPointerIsRetainedBetweenSteps)
{
    for (const NamedGrid& g : MatrixGrids())
    {
        Rig stable, rotating;
        ASSERT_TRUE(stable.Init(g.t)) << stable.err.AsCStr();
        ASSERT_TRUE(rotating.Init(g.t)) << rotating.err.AsCStr();
        Script s(g.t.biome.Size(), g.t.width, HighRowsFor(g.t));
        std::vector<std::unique_ptr<Script>> pool;
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t w = 0; w < 52; ++w)
        {
            stable.sim.Step(stable.params, WithWeek(s.Week(w), w), ex);
            // A brand new buffer set each week; every earlier set is destroyed-or-poisoned garbage.
            pool.push_back(std::make_unique<Script>(g.t.biome.Size(), g.t.width, HighRowsFor(g.t)));
            Script& fresh = *pool.back();
            const WaterInput in = WithWeek(fresh.Week(w), w);
            rotating.sim.Step(rotating.params, in, ex);
            for (auto& old : pool) old->Poison(w);
            std::string why;
            ASSERT_TRUE(SameSim(stable.sim, rotating.sim, why)) << g.name << " week " << w << ": " << why;
            if (pool.size() > 3) pool.erase(pool.begin());     // free the oldest buffers (stale pointers would dangle)
        }
    }
}

// Step allocates nothing: every scratch array, table and both field sets keep their data pointer and capacity over 104 weeks.
TEST(HydrologyPipelinePurity, StepDoesNotReallocateAnyScratchOrFieldArray)
{
    for (const NamedGrid& g : MatrixGrids())
    {
        Rig r;
        ASSERT_TRUE(r.Init(g.t)) << r.err.AsCStr();
        Script s(g.t.biome.Size(), g.t.width, HighRowsFor(g.t));
        const std::vector<PtrCap> before = AllocSnapshot(r.sim);
        ASSERT_GT(before.size(), 40u);
        Dia::ParallelExecutor::SerialExecutor ex;
        const uint32_t weeks = g.weeks == 26 ? 26 : 104;
        for (uint32_t w = 0; w < weeks; ++w) r.sim.Step(r.params, WithWeek(s.Week(w), w), ex);
        const std::vector<PtrCap> after = AllocSnapshot(r.sim);
        ASSERT_EQ(before.size(), after.size());
        for (size_t i = 0; i < before.size(); ++i)
        {
            EXPECT_EQ(before[i].first, after[i].first) << g.name << " array " << i << " data pointer moved";
            EXPECT_EQ(before[i].second, after[i].second) << g.name << " array " << i << " capacity changed";
        }
    }
}

// AC 25: serial, 1 / 2 / 7 / 16 ranges, one range per routing tree, reverse order and a second fresh serial sim all give
// bit-identical fields, basin state, passability and totals every week. Run in lockstep so the first diverging week is named.
TEST(HydrologyPipelineDeterminism, AllExecutorsBitIdenticalEveryWeek)
{
    for (const NamedGrid& g : MatrixGrids())
    {
        const uint32_t n = static_cast<uint32_t>(g.t.biome.Size());
        Script script(n, g.t.width, HighRowsFor(g.t));

        struct Lane { std::string name; std::unique_ptr<Rig> rig; std::unique_ptr<Dia::ParallelExecutor::IParallelExecutor> ex; };
        std::vector<Lane> lanes;
        auto add = [&](const char* name, std::unique_ptr<Dia::ParallelExecutor::IParallelExecutor> ex) {
            Lane l;
            l.name = name;
            l.rig = std::make_unique<Rig>();
            l.ex = std::move(ex);
            ASSERT_TRUE(l.rig->Init(g.t)) << l.rig->err.AsCStr();
            lanes.push_back(std::move(l));
        };
        add("serial", std::make_unique<Dia::ParallelExecutor::SerialExecutor>());
        add("serial again", std::make_unique<Dia::ParallelExecutor::SerialExecutor>());
        for (uint32_t k : { 1u, 2u, 7u, 16u })
            add(("fixed " + std::to_string(k)).c_str(), std::make_unique<HT::FixedRangeExecutor>(k));
        const uint32_t trees = lanes[0].rig->sim.TreeCount();
        ASSERT_GT(trees, 0u);
        add(("fixed per tree (" + std::to_string(trees) + ")").c_str(), std::make_unique<HT::FixedRangeExecutor>(trees));
        add("reverse", std::make_unique<HT::ReverseRangeExecutor>());
        add("reverse 7", std::make_unique<HT::ReverseRangeExecutor>(7));

        double iceSeen = 0.0, basinMin = 1e300, basinMax = -1e300, evapSeen = 0.0;
        uint64_t floodedWeeks = 0, glacierWeeks = 0;
        for (uint32_t w = 0; w < g.weeks; ++w)
        {
            const WaterInput in = WithWeek(script.Week(w), w);
            for (Lane& l : lanes) l.rig->sim.Step(l.rig->params, in, *l.ex);
            for (size_t i = 1; i < lanes.size(); ++i)
            {
                std::string why;
                ASSERT_TRUE(SameSim(lanes[0].rig->sim, lanes[i].rig->sim, why))
                    << g.name << " week " << w << " executor '" << lanes[i].name << "' differs from serial: " << why;
            }
            const WaterTotals& t = lanes[0].rig->sim.LastTotals();
            iceSeen = std::max(iceSeen, t.iceStore);
            basinMin = std::min(basinMin, t.basinStore);
            basinMax = std::max(basinMax, t.basinStore);
            evapSeen += t.basinEvapOut;
            floodedWeeks += t.floodedCells > 0;
            glacierWeeks += t.glacierCells > 0;
        }
        std::printf("[task23] %s weeks=%u trees=%u iceMax=%g basinStore=[%g,%g] basinEvap=%g floodedWeeks=%llu glacierWeeks=%llu\n",
                    g.name, g.weeks, trees, iceSeen, basinMin, basinMax, evapSeen,
                    static_cast<unsigned long long>(floodedWeeks), static_cast<unsigned long long>(glacierWeeks));
        // The script really drives the passes the matrix is meant to cover.
        EXPECT_GT(iceSeen, 0.0) << g.name << ": no freezing happened";
    }
}

// The same inputs twice from two fresh sims (one with a ranged executor) are identical, and a different input is not
// (the comparison can fail).
TEST(HydrologyPipelineDeterminism, SameInputsTwiceIdenticalAndDifferentInputsDiffer)
{
    const HydrologyTerrain t = MakeConfluenceAndLakesGrid();
    Rig a, b, c;
    ASSERT_TRUE(a.Init(t)) << a.err.AsCStr();
    ASSERT_TRUE(b.Init(t)) << b.err.AsCStr();
    ASSERT_TRUE(c.Init(t)) << c.err.AsCStr();
    Script s(t.biome.Size(), t.width, HighRowsFor(t));
    Dia::ParallelExecutor::SerialExecutor serial;
    HT::FixedRangeExecutor ranged(7);
    for (uint32_t w = 0; w < 52; ++w)
    {
        const WaterInput in = WithWeek(s.Week(w), w);
        a.sim.Step(a.params, in, serial);
        b.sim.Step(b.params, in, ranged);
        // c sees slightly less rain.
        std::vector<float> lessRain(s.rain);
        for (float& v : lessRain) v *= 0.5f;
        WaterInput other = in;
        other.waterToGround = lessRain.data();
        c.sim.Step(c.params, other, serial);
        std::string why;
        ASSERT_TRUE(SameSim(a.sim, b.sim, why)) << "week " << w << ": " << why;
    }
    std::string why;
    EXPECT_FALSE(SameSim(a.sim, c.sim, why)) << "halved rain left no trace: the comparison is blind";
}

// Report-only ballpark (water-pipeline task 26): Large grid, 26 weeks, serial and 8-way ranged. Never fails. Per-pass
// numbers come from the Hydrology.* profile scopes in a profiler session; here only Step as a whole is timed.
TEST(HydrologyPipelineTiming, LargeGridMsPerWeekReport)
{
    HydrologyTerrain t = MakeLargeWorld();
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    std::vector<BiomeIndex> land;
    for (uint32_t b = 0; b < reg.Count(); ++b)
        if (b != reg.Role(BiomeRole::Ocean) && b != reg.Role(BiomeRole::Lake)) land.push_back(static_cast<BiomeIndex>(b));
    for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = land[(c * 7u + c / t.width) % land.size()];
    for (uint32_t x = 0; x < t.width; ++x) SetOcean(t, At(t, x, t.height - 1));

    constexpr uint32_t kWeeks = 26;
    Dia::ParallelExecutor::SerialExecutor serial;
    HT::FixedRangeExecutor ranged(8);
    for (int mode = 0; mode < 2; ++mode)
    {
        Rig rig;
        ASSERT_TRUE(rig.Init(t)) << rig.err.AsCStr();
        Script s(t.biome.Size(), t.width, HighRowsFor(t));
        Dia::ParallelExecutor::IParallelExecutor& ex = mode == 0 ? static_cast<Dia::ParallelExecutor::IParallelExecutor&>(serial)
                                                                  : static_cast<Dia::ParallelExecutor::IParallelExecutor&>(ranged);
        double totalMs = 0.0;
        for (uint32_t w = 0; w < kWeeks; ++w)
        {
            const WaterInput in = WithWeek(s.Week(w), w);
            const auto t0 = std::chrono::steady_clock::now();
            rig.sim.Step(rig.params, in, ex);
            totalMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        }
        std::printf("[hydro-timing] %s %ux%u cells=%u weeks=%u avg=%.3f ms/week trees=%u largestTreeNodes=%u\n",
                    mode == 0 ? "serial" : "ranged8", static_cast<uint32_t>(t.width), static_cast<uint32_t>(t.height),
                    static_cast<uint32_t>(t.biome.Size()), kWeeks, totalMs / kWeeks, rig.sim.TreeCount(), rig.sim.LargestTreeNodes());
        // Timing is report-only; assert only that the run did real work (the sim holds water after 26 weeks).
        EXPECT_GT(rig.sim.LastTotals().storage, 0.0);
    }
}
