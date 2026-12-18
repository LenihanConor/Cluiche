#include <gtest/gtest.h>
#include <World/Hydrology/Debug/ExplainHydroCell.h>
#include <World/Hydrology/Debug/WaterByStore.h>
#include "HydrologyStageTestFixture.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

#include <DraoiHexWorldHydrology/HydrologyDerive.h>
#include <DraoiHexWorldHydrology/HydrologyRouting.h>

// Task 14 (AC 11 re-expressed, AC 17). Suite prefix HydrologyWaterByStore.
namespace
{
using CoW::Hydrology::WaterByStore;
using Draoi::HexWorld::Hydrology::WaterTotals;

TEST(HydrologyWaterByStore, CopiesEveryFieldFromTotals)
{
    WaterTotals t;
    t.in = 1; t.seaOut = 2; t.etOut = 3; t.drawOut = 4; t.drawUnmet = 5; t.basinEvapOut = 6; t.fixedLakeMakeup = 7;
    t.storage = 8; t.error = 9;
    t.soilStore = 10; t.groundStore = 11; t.surfaceStore = 12; t.riverStore = 13; t.basinStore = 14; t.iceStore = 15; t.glacierStore = 16;
    t.floodedCells = 17; t.deepCells = 18; t.glacierCells = 19; t.largestTreeNodes = 20;
    const WaterByStore w = WaterByStore::FromTotals(t);
    EXPECT_EQ(1, w.in); EXPECT_EQ(2, w.seaOut); EXPECT_EQ(3, w.etOut); EXPECT_EQ(4, w.drawOut);
    EXPECT_EQ(5, w.drawUnmet); EXPECT_EQ(6, w.basinEvapOut); EXPECT_EQ(7, w.fixedLakeMakeup);
    EXPECT_EQ(8, w.storage); EXPECT_EQ(9, w.error);
    EXPECT_EQ(10, w.soil); EXPECT_EQ(11, w.ground); EXPECT_EQ(12, w.surface); EXPECT_EQ(13, w.riverStore);
    EXPECT_EQ(14, w.basins); EXPECT_EQ(15, w.ice); EXPECT_EQ(16, w.glacier);
    EXPECT_EQ(17u, w.floodedCells); EXPECT_EQ(18u, w.deepCells); EXPECT_EQ(19u, w.glacierCells);
    EXPECT_EQ(20u, w.largestTreeNodes);
    EXPECT_TRUE(w.largestTreeNodesKnown);
}

TEST(HydrologyWaterByStore, DefaultRecordIsUnknownTreeSize)
{
    const WaterByStore w;
    EXPECT_FALSE(w.largestTreeNodesKnown);
    EXPECT_EQ(0.0, w.StoreSum());
}

// AC 11: on a stepped hand-built grid the stores sum to storage and the flows match the totals.
TEST(HydrologyWaterByStore, StoresSumToStorageOverSeveralWeeks)
{
    HydrologySimulation sim;
    const HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(sim.Initialise(MakeLandTerrain(), params, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
    FixedWaterInput driver(kW * kH);
    ASSERT_TRUE(driver.SetConstant(0.6f, 0.7f));
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t w = 0; w < 6; ++w)
    {
        sim.Step(params, driver.ForWeek(w), ex);
        const WaterTotals& t = sim.LastTotals();
        const WaterByStore s = WaterByStore::FromTotals(t);
        const double scale = std::max(1.0, std::fabs(t.storage));
        EXPECT_NEAR(t.storage, s.StoreSum(), 1e-6 * scale) << "week " << w;
        EXPECT_GT(s.in, 0.0) << "week " << w;
        EXPECT_EQ(t.in, s.in);
        EXPECT_EQ(t.seaOut, s.seaOut);
        EXPECT_EQ(t.etOut, s.etOut);
        EXPECT_EQ(t.drawOut, s.drawOut);
        EXPECT_EQ(t.basinEvapOut, s.basinEvapOut);
        EXPECT_EQ(t.error, s.error);
        EXPECT_EQ(sim.LargestTreeNodes(), s.largestTreeNodes);
        EXPECT_TRUE(s.largestTreeNodesKnown);
    }
}

// AC 17: worst-case text of each event payload (compact JSON, %.9g floats, 10-digit unsigned ints, widest float text).
// Task 26 (HydrologyHistoryEvents) must serialise with this same format.
const float kWorstFloat = -std::numeric_limits<float>::max();   // "-3.40282347e+38", the widest %.9g text
const uint32_t kMaxU = std::numeric_limits<uint32_t>::max();


template <class... A>
std::string Format(const char* fmt, A... a)
{
    char buf[2048];
    std::snprintf(buf, sizeof(buf), fmt, a...);
    return buf;
}

TEST(HydrologyWaterByStore, EventPayloadsStayUnderOneKilobyte)
{
    const std::string payloads[] = {
        Format("{\"id\":%u,\"size\":%u,\"anchor\":%u,\"peakRatio\":%.9g}", kMaxU, kMaxU, kMaxU, kWorstFloat),
        Format("{\"id\":%u,\"weeks\":%u,\"peakSize\":%u}", kMaxU, kMaxU, kMaxU),
        Format("{\"id\":%u,\"size\":%u,\"anchor\":%u,\"region\":%u}", kMaxU, kMaxU, kMaxU, kMaxU),
        Format("{\"basin\":%u,\"level\":%.9g,\"kind\":\"high\",\"previous\":%.9g}", kMaxU, kWorstFloat, kWorstFloat),
        Format("{\"riverFraction\":%.9g,\"week\":%u}", kWorstFloat, kMaxU),
    };
    for (const std::string& p : payloads)
    {
        EXPECT_GT(p.size(), 10u);
        EXPECT_LT(p.size(), 1024u) << p;
    }
}
}

// Task 15 (AC 7, AC 8 pure half). Suite prefix HydrologyExplainCell.
namespace
{
using namespace Draoi::HexWorld::Hydrology;
using CoW::Hydrology::ExplainHydroCell;
using CoW::Hydrology::HydroCellExplanation;
using CoW::Hydrology::PassabilityReason;

const char* RowText(const HydroCellExplanation& e, const char* label)
{
    for (uint32_t i = 0; i < e.rowCount; ++i)
        if (std::strcmp(e.rows[i].label, label) == 0) return e.rows[i].text;
    return nullptr;
}

bool AnyBasinRow(const HydroCellExplanation& e)
{
    for (uint32_t i = 0; i < e.rowCount; ++i)
        if (std::strncmp(e.rows[i].label, "Basin", 5) == 0 || std::strcmp(e.rows[i].label, "Percent of spill") == 0 ||
            std::strcmp(e.rows[i].label, "Spill cell") == 0) return true;
    return false;
}

// Working basin containing `cell`, kNoBasin when none (test-side scan, independent of the explainer).
uint32_t WorkingBasinOf(const HydrologySimulation& sim, uint32_t cell)
{
    const HydrologyTerrain& t = sim.Terrain();
    for (uint32_t w = 0; w < sim.WorkingBasins().Size(); ++w)
    {
        const BasinRecord& r = t.basins[sim.WorkingBasins()[w]];
        for (uint32_t i = 0; i < r.cellCount; ++i)
            if (t.basinCells[r.firstCell + i] == cell) return w;
    }
    return kNoBasin;
}

// Lake basin 0 = column x=1, rows 1..4: cells 11, 21, 31, 41 with beds 8, 7.5, 7.5, 8.5; spill height 9. Cell 21 is the
// protected crossing. River chain starts at cell 72. Cell 5 is a plain land cell with soil_depth_mult 1.5.
constexpr uint32_t kCrossingCell = 21, kDeepCell = 31, kRiverCell = 72, kLandCell = 5;

struct ExplainWorld
{
    HydrologySimulation sim;
    HydrologyParameters initParams;   // what the sim was initialised and stepped with
    HydrologyParameters p;            // the explain parameters (hand-picked literals)
    uint32_t riverDown = 0;

    void Build()
    {
        initParams = MakeTestParameters(T::ShippedBiomeRegistry());
        p = initParams;
        HydrologyTerrain t = MakeLandTerrain();
        t.isProtected[kCrossingCell] = 1;
        t.soilDepthMult[kLandCell] = 1.5f;
        const Dia::Geometry2D::HexTopology topo(t.width, t.height);
        riverDown = topo.NeighbourAt(kRiverCell, t.flowDirection[kRiverCell]);
        t.elevation[kRiverCell] = t.bedElevation[kRiverCell] = 3.5f;
        t.elevation[riverDown] = t.bedElevation[riverDown] = 3.0f;
        Dia::Core::Containers::String256 err;
        ASSERT_TRUE(sim.Initialise(t, initParams, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
        p.routingReleaseMin = 0.2f; p.routingReleaseSlope = 0.4f; p.routingReleaseFloor = 0.1f; p.routingReleaseCeil = 0.9f;
        p.floodBankfullFactor = 2.0f; p.floodMinFlow = 0.5f;
        p.soilCapacity[T::B("Biome.Grassland")] = 2.0f;
    }

    // Overwrites the committed state through RestoreCommitted (re-derives level, openWater and passability).
    void Restore(const HydrologyFields& f, const BasinState& b)
    {
        ASSERT_TRUE(sim.RestoreCommitted(0, f, b, sim.Terrain().biome));
    }
};

TEST(HydrologyExplainCell, HandComputedLiteralValues)
{
    ExplainWorld w;
    w.Build();
    ASSERT_EQ(0u, w.sim.WorkingBasins()[0]);
    ASSERT_FLOAT_EQ(20.0f, w.p.basinDepthScale);
    ASSERT_LT(w.p.basinFordDepth, 8.0f);
    ASSERT_NE(0u, w.sim.Terrain().isRiver[kRiverCell]);
    ASSERT_EQ(w.riverDown, w.sim.Downstream()[kRiverCell]);
    HydrologyFields f = w.sim.Fields();
    BasinState b = w.sim.Basins();
    f.riverFlow[kRiverCell] = 3.0f;
    f.meanFlow[kRiverCell] = 1.0f;
    b.volume[0] = 45.0f;   // capacity = (1 + 1.5 + 1.5 + 0.5) * 20 = 90, so 50 percent
    b.iceFraction[0] = 0.0f;
    w.Restore(f, b);

    // River cell: drop 0.5 -> release = clamp(0.2 + 0.4 * 0.5, 0.1, 0.9) = 0.4; threshold = 2 * max(1, 0.5) = 2; ratio 3 / 2 = 1.5.
    const HydroCellExplanation r = ExplainHydroCell(w.sim, w.p, kRiverCell);
    ASSERT_TRUE(r.valid);
    EXPECT_TRUE(r.isRiver);
    EXPECT_NEAR(0.5f, r.drop, 1e-6f);
    EXPECT_NEAR(0.4f, r.releaseRate, 1e-6f);
    EXPECT_TRUE(r.hasFloodRatio);
    EXPECT_NEAR(2.0f, r.floodThreshold, 1e-6f);
    EXPECT_NEAR(1.5f, r.floodRatio, 1e-6f);
    EXPECT_FALSE(r.inBasin);
    EXPECT_FALSE(AnyBasinRow(r));
    ASSERT_NE(nullptr, RowText(r, "Flood ratio"));
    ASSERT_NE(nullptr, RowText(r, "Release rate"));

    // Plain land cell: effective soil capacity = 2.0 (biome map) * 1.5 (soil_depth_mult) = 3.0.
    const HydroCellExplanation land = ExplainHydroCell(w.sim, w.p, kLandCell);
    EXPECT_NEAR(2.0f, land.soilCapacity, 1e-6f);
    EXPECT_NEAR(1.5f, land.soilDepthMult, 1e-6f);
    EXPECT_NEAR(3.0f, land.effectiveSoilCapacity, 1e-6f);
    EXPECT_FALSE(land.hasFloodRatio);
    EXPECT_EQ(nullptr, RowText(land, "Flood ratio"));
    EXPECT_EQ(Passability::Dry, land.passability);
    EXPECT_EQ(PassabilityReason::Dry, land.passabilityReason);

    // Lake basin at volume 45: knots (7.5,0) (8, 20) (8.5, 50) (9, 90) -> level 8 + 25/60; depth at bed 7.5 = (level - 7.5) * 20.
    const HydroCellExplanation c = ExplainHydroCell(w.sim, w.p, kCrossingCell);
    ASSERT_TRUE(c.inBasin);
    EXPECT_EQ(0u, c.basinId);
    EXPECT_TRUE(c.basinIsLake);
    EXPECT_NEAR(90.0f, c.basinCapacity, 1e-3f);
    EXPECT_NEAR(45.0f, c.basinVolume, 1e-6f);
    EXPECT_NEAR(50.0f, c.percentOfSpill, 1e-3f);
    EXPECT_NEAR(8.0f + 25.0f / 60.0f, c.basinLevel, 1e-4f);
    EXPECT_TRUE(c.inundated);
    EXPECT_NEAR((8.0f + 25.0f / 60.0f - 7.5f) * 20.0f, c.basinDepth, 1e-3f);   // 18.333
    EXPECT_EQ(51u, c.spillCell);   // (x=1, row 5)
    EXPECT_FALSE(c.hasFloodRatio);   // not a river cell
    // Protected crossing: Deep by depth, capped to Fordable.
    EXPECT_EQ(Passability::Fordable, c.passability);
    EXPECT_EQ(PassabilityReason::FordableCrossingCap, c.passabilityReason);
    ASSERT_NE(nullptr, RowText(c, "Percent of spill"));
    ASSERT_NE(nullptr, RowText(c, "Basin depth"));
    ASSERT_NE(nullptr, RowText(c, "Passability reason"));
    EXPECT_NE(nullptr, std::strstr(RowText(c, "Passability reason"), "crossing"));

    // Same basin, unprotected bed-7.5 cell: Deep.
    const HydroCellExplanation d = ExplainHydroCell(w.sim, w.p, kDeepCell);
    EXPECT_EQ(Passability::Deep, d.passability);
    EXPECT_EQ(PassabilityReason::Deep, d.passabilityReason);
}

// AC 7: every value equals what the pipeline helpers return for the same cell, over every cell after several steps.
TEST(HydrologyExplainCell, MatchesPipelineHelpersOnEveryCell)
{
    ExplainWorld w;
    w.Build();
    FixedWaterInput driver(kN);
    ASSERT_TRUE(driver.SetConstant(0.6f, 0.7f));
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t k = 0; k < 6; ++k) w.sim.Step(w.initParams, driver.ForWeek(k), ex);
    const HydrologyParameters& p = w.initParams;
    const HydrologyTerrain& t = w.sim.Terrain();
    for (uint32_t c = 0; c < kN; ++c)
    {
        const HydroCellExplanation e = ExplainHydroCell(w.sim, p, c);
        ASSERT_TRUE(e.valid) << c;
        ASSERT_LE(e.rowCount, 64u);
        const uint32_t d = w.sim.Downstream()[c];
        const float drop = d == Dia::Geometry2D::kNoCell ? 0.0f : std::max(0.0f, t.elevation[c] - t.elevation[d]);
        EXPECT_FLOAT_EQ(ReleaseRate(p, t.isRiver[c] != 0, drop), e.releaseRate) << c;
        EXPECT_FLOAT_EQ(w.sim.EffectiveSoilCapacity()[c], e.effectiveSoilCapacity) << c;
        EXPECT_FLOAT_EQ(p.soilCapacity[t.biome[c]] * t.soilDepthMult[c], e.effectiveSoilCapacity) << c;

        const uint32_t b = WorkingBasinOf(w.sim, c);
        EXPECT_EQ(b != kNoBasin, e.inBasin) << c;
        EXPECT_EQ(b != kNoBasin, RowText(e, "Basin") != nullptr) << c;
        EXPECT_EQ(b != kNoBasin, AnyBasinRow(e)) << c;
        EXPECT_EQ(static_cast<uint8_t>(DerivePassability(t, p, w.sim.Fields(), w.sim.Basins(), c, b)),
                  static_cast<uint8_t>(e.passability)) << c;
        EXPECT_EQ(w.sim.Fields().passability[c], static_cast<uint8_t>(e.passability)) << c;
        if (b != kNoBasin)
        {
            BasinCurve curve;
            curve.Build(t, t.basins[w.sim.WorkingBasins()[b]], p.basinDepthScale);
            const float cap = curve.Capacity();
            const float vol = w.sim.Basins().volume[b];
            EXPECT_FLOAT_EQ(cap, e.basinCapacity) << c;
            EXPECT_FLOAT_EQ(cap > 0.0f ? 100.0f * vol / cap : 0.0f, e.percentOfSpill) << c;
            EXPECT_FLOAT_EQ(w.sim.Basins().level[b], e.basinLevel) << c;
            const bool inund = IsInundated(t, w.sim.Basins(), c, b);
            EXPECT_EQ(inund, e.inundated) << c;
            const float depth = inund ? (w.sim.Basins().level[b] - t.bedElevation[c]) * p.basinDepthScale : 0.0f;
            EXPECT_FLOAT_EQ(depth, e.basinDepth) << c;
        }
        if (t.isRiver[c])
        {
            const float thr = p.floodBankfullFactor * std::max(w.sim.Fields().meanFlow[c], p.floodMinFlow);
            EXPECT_TRUE(e.hasFloodRatio) << c;
            EXPECT_FLOAT_EQ(thr, e.floodThreshold) << c;
            if (thr > 0.0f) EXPECT_FLOAT_EQ(w.sim.Fields().riverFlow[c] / thr, e.floodRatio) << c;
        }
        else EXPECT_FALSE(e.hasFloodRatio) << c;
    }
}

TEST(HydrologyExplainCell, PassabilityReasons)
{
    ExplainWorld w;
    w.Build();
    ASSERT_GT(w.p.freezeIceCrossingMin, 0.0f);
    ASSERT_LE(w.p.freezeIceCrossingMin, 1.0f);
    HydrologyFields f = w.sim.Fields();
    BasinState b = w.sim.Basins();
    b.volume[0] = 45.0f;
    b.iceFraction[0] = 0.0f;
    f.flooded[kLandCell] = 1;
    f.ice[kRiverCell] = 1.0f;
    w.Restore(f, b);
    EXPECT_EQ(PassabilityReason::Wet, ExplainHydroCell(w.sim, w.p, kLandCell).passabilityReason);
    EXPECT_EQ(Passability::Wet, ExplainHydroCell(w.sim, w.p, kLandCell).passability);
    EXPECT_EQ(PassabilityReason::FrozenRiver, ExplainHydroCell(w.sim, w.p, kRiverCell).passabilityReason);
    EXPECT_EQ(Passability::Frozen, ExplainHydroCell(w.sim, w.p, kRiverCell).passability);
    EXPECT_EQ(PassabilityReason::Deep, ExplainHydroCell(w.sim, w.p, kDeepCell).passabilityReason);
    EXPECT_EQ(PassabilityReason::FordableCrossingCap, ExplainHydroCell(w.sim, w.p, kCrossingCell).passabilityReason);

    // A shallow cell: bed 8.5 (cell 41) at a level just above it.
    b.volume[0] = 51.0f;   // level just above 8.5 (volume at 8.5 is 50, slope 80 per unit above), depth (0.0125) * 20 = 0.25
    w.Restore(f, b);
    const HydroCellExplanation s = ExplainHydroCell(w.sim, w.p, 41);
    ASSERT_TRUE(s.inundated);
    if (s.basinDepth <= w.p.basinFordDepth)
    {
        EXPECT_EQ(PassabilityReason::FordableShallow, s.passabilityReason);
        EXPECT_EQ(Passability::Fordable, s.passability);
    }
    else EXPECT_EQ(PassabilityReason::Deep, s.passabilityReason);

    b.iceFraction[0] = 1.0f;
    w.Restore(f, b);
    EXPECT_EQ(PassabilityReason::FrozenLake, ExplainHydroCell(w.sim, w.p, kDeepCell).passabilityReason);
    EXPECT_EQ(Passability::Frozen, ExplainHydroCell(w.sim, w.p, kDeepCell).passability);
}

// AC 8 (pure half): a cell outside any basin has no basin rows; out of range or uninitialised gives no rows; 64-row cap.
TEST(HydrologyExplainCell, NoBasinRowsOutsideABasin)
{
    ExplainWorld w;
    w.Build();
    const HydroCellExplanation land = ExplainHydroCell(w.sim, w.p, kLandCell);
    ASSERT_TRUE(land.valid);
    EXPECT_GT(land.rowCount, 0u);
    EXPECT_FALSE(land.inBasin);
    EXPECT_FALSE(AnyBasinRow(land));
    EXPECT_NE(nullptr, RowText(land, "Effective soil capacity"));
    EXPECT_NE(nullptr, RowText(land, "Soil moisture"));
    EXPECT_NE(nullptr, RowText(land, "Passability"));
    const HydroCellExplanation lake = ExplainHydroCell(w.sim, w.p, kCrossingCell);
    EXPECT_TRUE(AnyBasinRow(lake));
}

TEST(HydrologyExplainCell, OutOfRangeAndUninitialisedGiveNoRows)
{
    ExplainWorld w;
    w.Build();
    for (uint32_t c : { kN, kN + 1, 0xFFFFFFFEu, 0xFFFFFFFFu })
    {
        const HydroCellExplanation e = ExplainHydroCell(w.sim, w.p, c);
        EXPECT_FALSE(e.valid) << c;
        EXPECT_EQ(0u, e.rowCount) << c;
    }
    const HydrologySimulation fresh;
    const HydroCellExplanation e = ExplainHydroCell(fresh, w.p, 0);
    EXPECT_FALSE(e.valid);
    EXPECT_EQ(0u, e.rowCount);
}

TEST(HydrologyExplainCell, NeverMoreThan64RowsAndTruncatesDeterministically)
{
    ExplainWorld w;
    w.Build();
    for (uint32_t c = 0; c < kN; ++c) EXPECT_LE(ExplainHydroCell(w.sim, w.p, c).rowCount, 64u) << c;

    HydroCellExplanation e;
    for (uint32_t i = 0; i < 100; ++i)
    {
        char label[16];
        std::snprintf(label, sizeof(label), "r%u", i);
        const bool added = CoW::Hydrology::AppendExplainRow(e, label, "x");
        EXPECT_EQ(i < 64, added) << i;
    }
    ASSERT_EQ(64u, e.rowCount);
    EXPECT_STREQ("r0", e.rows[0].label);
    EXPECT_STREQ("r63", e.rows[63].label);
}

TEST(HydrologyExplainCell, LakesOnlyWorldInundatedCellIsDeepLakesOnlyUnlessProtected)
{
    HydrologySimulation sim;
    const HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
    HydrologyTerrain t = MakeLakesOnlyWorld();
    const Draoi::HexWorld::BiomeIndex land = T::B("Biome.Grassland");
    for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = land;
    uint32_t lakeCell = 0xFFFFFFFFu;
    for (uint32_t c = 0; c < t.biome.Size() && lakeCell == 0xFFFFFFFFu; ++c)
        for (uint32_t k = 0; k < t.basinCells.Size(); ++k)
            if (t.basinCells[k] == c) { lakeCell = c; break; }
    ASSERT_NE(0xFFFFFFFFu, lakeCell);
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(sim.Initialise(t, params, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
    const HydroCellExplanation e = ExplainHydroCell(sim, params, lakeCell);
    ASSERT_TRUE(e.inBasin);
    ASSERT_TRUE(e.inundated);
    EXPECT_EQ(Passability::Deep, e.passability);
    EXPECT_EQ(PassabilityReason::DeepLakesOnly, e.passabilityReason);
}
}

// Task 16 (AC 22 to 25 live-record half). Suite prefix HydrologyFindQueries. Reuses ExplainWorld above.
#include <World/Hydrology/Debug/BalanceRun.h>
#include <World/Hydrology/Debug/HydroFindQueries.h>
#include <World/Hydrology/Debug/LakeRecordTracker.h>
#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <algorithm>
#include <vector>

namespace
{
using CoW::Hydrology::BuildBasinsReply;
using CoW::Hydrology::BuildFindReply;
using CoW::Hydrology::BuildStateReply;
using CoW::Hydrology::HydrologyCommand;
using CoW::Hydrology::HydrologyCommandKind;
using CoW::Hydrology::HydrologyFindKind;
using CoW::Hydrology::HydroFindInputs;
using CoW::Hydrology::HydroStateInputs;

constexpr size_t kReplyCap = 16384;

size_t ReplySize(const Json::Value& v) { return Json::FastWriter().write(v).size(); }

HydrologyCommand StateCmd() { HydrologyCommand c; c.kind = HydrologyCommandKind::State; return c; }
HydrologyCommand BasinsCmd() { HydrologyCommand c; c.kind = HydrologyCommandKind::Basins; return c; }
HydrologyCommand FindCmd(HydrologyFindKind k, uint32_t limit = 50)
{
    HydrologyCommand c; c.kind = HydrologyCommandKind::Find; c.findKind = k; c.limit = limit; return c;
}

void StepWeeks(ExplainWorld& w, uint32_t weeks)
{
    FixedWaterInput driver(kN);
    ASSERT_TRUE(driver.SetConstant(0.6f, 0.7f));
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t i = 0; i < weeks; ++i) { w.sim.Step(w.initParams, driver.ForWeek(i), ex); }
}

// Fills every working basin to `fraction` of its capacity through RestoreCommitted.
void FillBasins(ExplainWorld& w, float fraction)
{
    HydrologyFields f = w.sim.Fields();
    BasinState b = w.sim.Basins();
    for (uint32_t i = 0; i < b.volume.Size(); ++i)
    {
        const BasinRecord& r = w.sim.Terrain().basins[w.sim.WorkingBasins()[i]];
        BasinCurve c;
        c.Build(w.sim.Terrain(), r, w.p.basinDepthScale);
        b.volume[i] = c.Capacity() * fraction;
        b.iceFraction[i] = 0.0f;
    }
    w.Restore(f, b);
}

TEST(HydrologyFindQueries, StateWithoutCellHasDocumentedKeys)
{
    ExplainWorld w; w.Build();
    StepWeeks(w, 4);
    HydroStateInputs in; in.inputSource = "weather"; in.parameterSource = "file";
    const Json::Value r = BuildStateReply(w.sim, w.p, StateCmd(), in);
    ASSERT_TRUE(r["success"].asBool());
    for (const char* k : { "week", "cellCount", "basinCount", "droppedBasins", "basinsFromLakesOnly", "inputSource",
                           "parameterSource", "error", "largestTreeNodes", "floodedCells", "deepCells", "glacierCells", "water", "flows" })
        EXPECT_TRUE(r.isMember(k)) << k;
    EXPECT_EQ("weather", r["inputSource"].asString());
    EXPECT_EQ("file", r["parameterSource"].asString());
    EXPECT_EQ(w.sim.LargestTreeNodes(), r["largestTreeNodes"].asUInt());
    EXPECT_GT(r["largestTreeNodes"].asUInt(), 0u);
    EXPECT_EQ(kN, r["cellCount"].asUInt());
    EXPECT_EQ(w.sim.WorkingBasins().Size(), r["basinCount"].asUInt());
    const Json::Value& water = r["water"];
    for (const char* k : { "surface", "soil", "ground", "riverStore", "ice", "glacier", "basins", "storage" }) EXPECT_TRUE(water.isMember(k)) << k;
    for (const char* k : { "in", "seaOut", "etOut", "drawOut", "drawUnmet", "basinEvapOut", "fixedLakeMakeup" }) EXPECT_TRUE(r["flows"].isMember(k)) << k;
    const auto totals = CoW::Hydrology::WaterByStore::FromTotals(w.sim.LastTotals());
    EXPECT_DOUBLE_EQ(totals.storage, water["storage"].asDouble());
    EXPECT_DOUBLE_EQ(totals.soil, water["soil"].asDouble());
    EXPECT_DOUBLE_EQ(totals.error, r["error"].asDouble());
    EXPECT_GT(totals.in, 0.0);
    EXPECT_DOUBLE_EQ(totals.in, r["flows"]["in"].asDouble());
    EXPECT_LT(ReplySize(r), kReplyCap);
}

TEST(HydrologyFindQueries, StateWithCellReturnsTheExplainRows)
{
    ExplainWorld w; w.Build();
    StepWeeks(w, 2);
    HydrologyCommand c = StateCmd(); c.hasCell = true; c.cell = kRiverCell;
    const Json::Value r = BuildStateReply(w.sim, w.p, c, HydroStateInputs());
    ASSERT_TRUE(r["success"].asBool());
    EXPECT_EQ(kRiverCell, r["cell"].asUInt());
    const HydroCellExplanation e = ExplainHydroCell(w.sim, w.p, kRiverCell);
    ASSERT_GT(e.rowCount, 0u);
    ASSERT_EQ(e.rowCount, r["rows"].size());
    for (uint32_t i = 0; i < e.rowCount; ++i)
    {
        EXPECT_EQ(std::string(e.rows[i].label), r["rows"][i]["label"].asString());
        EXPECT_EQ(std::string(e.rows[i].text), r["rows"][i]["text"].asString());
    }
    EXPECT_FALSE(r.isMember("water"));
}

TEST(HydrologyFindQueries, StateWithCellOutOfRangeIsAnErrorNamingTheField)
{
    ExplainWorld w; w.Build();
    HydrologyCommand c = StateCmd(); c.hasCell = true; c.cell = kN;
    const Json::Value r = BuildStateReply(w.sim, w.p, c, HydroStateInputs());
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ("cell", r["field"].asString());
    EXPECT_NE(std::string::npos, r["error"].asString().find("cell"));
}

TEST(HydrologyFindQueries, BasinsListsEveryBasinWithItsValues)
{
    ExplainWorld w; w.Build();
    FillBasins(w, 0.5f);
    const Json::Value r = BuildBasinsReply(w.sim, w.p, BasinsCmd());
    ASSERT_TRUE(r["success"].asBool());
    const uint32_t n = w.sim.WorkingBasins().Size();
    ASSERT_EQ(3u, n);
    EXPECT_EQ(n, r["count"].asUInt());
    ASSERT_EQ(n, r["basins"].size());
    EXPECT_FALSE(r.isMember("next"));
    for (uint32_t i = 0; i < n; ++i)
    {
        const Json::Value& b = r["basins"][i];
        const BasinRecord& rec = w.sim.Terrain().basins[w.sim.WorkingBasins()[i]];
        EXPECT_EQ(i, b["id"].asUInt());
        EXPECT_NEAR(w.sim.Basins().volume[i], b["volume"].asDouble(), 1e-4);
        EXPECT_NEAR(w.sim.Basins().level[i], b["level"].asDouble(), 1e-4);
        EXPECT_NEAR(50.0, b["percentOfSpill"].asDouble(), 1e-3);
        EXPECT_EQ(rec.spillCell, b["spillCell"].asUInt());
        EXPECT_EQ(rec.isLake != 0, b["isLake"].asBool());
        EXPECT_EQ(w.sim.InundatedCounts()[i], b["inundatedCells"].asUInt());
    }
    EXPECT_NEAR(90.0, r["basins"][0]["capacity"].asDouble(), 1e-3);
}

TEST(HydrologyFindQueries, BasinsPagesAtTheByteBudgetAndNextResumes)
{
    ExplainWorld w; w.Build();
    FillBasins(w, 0.5f);
    // Budget 1 byte: every page holds the one mandatory basin.
    std::vector<uint32_t> seen;
    HydrologyCommand c = BasinsCmd();
    for (uint32_t guard = 0; guard < 10; ++guard)
    {
        const Json::Value r = BuildBasinsReply(w.sim, w.p, c, 1);
        ASSERT_TRUE(r["success"].asBool());
        ASSERT_EQ(1u, r["basins"].size());
        seen.push_back(r["basins"][0]["id"].asUInt());
        EXPECT_EQ(3u, r["count"].asUInt());
        if (!r.isMember("next")) { break; }
        c.cursor = r["next"]["from"].asUInt();
        EXPECT_EQ(seen.size(), c.cursor);
    }
    ASSERT_EQ(3u, seen.size());
    EXPECT_EQ(0u, seen[0]); EXPECT_EQ(1u, seen[1]); EXPECT_EQ(2u, seen[2]);

    // A budget that fits two entries but not three splits 2 + 1.
    const size_t one = ReplySize(BuildBasinsReply(w.sim, w.p, BasinsCmd(), 1)["basins"][0]);
    const Json::Value p1 = BuildBasinsReply(w.sim, w.p, BasinsCmd(), static_cast<uint32_t>(one * 2 + one / 2));
    EXPECT_EQ(2u, p1["basins"].size());
    ASSERT_TRUE(p1.isMember("next"));
    EXPECT_EQ(2u, p1["next"]["from"].asUInt());
    HydrologyCommand c2 = BasinsCmd(); c2.cursor = 2;
    const Json::Value p2 = BuildBasinsReply(w.sim, w.p, c2, static_cast<uint32_t>(one * 2 + one / 2));
    EXPECT_EQ(1u, p2["basins"].size());
    EXPECT_FALSE(p2.isMember("next"));
}

TEST(HydrologyFindQueries, BasinsLimitCapsThePageAndCursorPastTheEndIsEmpty)
{
    ExplainWorld w; w.Build();
    HydrologyCommand c = BasinsCmd(); c.limit = 2;
    const Json::Value r = BuildBasinsReply(w.sim, w.p, c);
    EXPECT_EQ(2u, r["basins"].size());
    EXPECT_EQ(2u, r["next"]["from"].asUInt());
    c.limit = 50; c.cursor = 3;
    const Json::Value past = BuildBasinsReply(w.sim, w.p, c);
    ASSERT_TRUE(past["success"].asBool());
    EXPECT_EQ(0u, past["basins"].size());
    EXPECT_FALSE(past.isMember("next"));
}

TEST(HydrologyFindQueries, BasinsWithAnIdReturnsOneInDetail)
{
    ExplainWorld w; w.Build();
    FillBasins(w, 0.5f);
    HydrologyCommand c = BasinsCmd(); c.hasBasin = true; c.basin = 0;
    const Json::Value r = BuildBasinsReply(w.sim, w.p, c);
    ASSERT_TRUE(r["success"].asBool());
    const Json::Value& b = r["basin"];
    EXPECT_EQ(0u, b["id"].asUInt());
    for (const char* k : { "level", "volume", "capacity", "percentOfSpill", "spillCell", "isLake", "inundatedCells", "iceFraction",
                           "footprintCells", "spillHeight", "lowestBed", "pitCell" })
        EXPECT_TRUE(b.isMember(k)) << k;
    EXPECT_EQ(4u, b["footprintCells"].asUInt());
    EXPECT_FLOAT_EQ(9.0f, static_cast<float>(b["spillHeight"].asDouble()));
    EXPECT_FLOAT_EQ(7.5f, static_cast<float>(b["lowestBed"].asDouble()));
    EXPECT_FALSE(r.isMember("basins"));

    c.basin = 3;   // one past the last
    const Json::Value bad = BuildBasinsReply(w.sim, w.p, c);
    EXPECT_FALSE(bad["success"].asBool());
    EXPECT_EQ("id", bad["field"].asString());
}

TEST(HydrologyFindQueries, FindFloodsListsPlantedSets)
{
    ExplainWorld w; w.Build();
    HydrologyFields f = w.sim.Fields();
    const uint32_t a = kRiverCell, b = w.riverDown, lone = kLandCell;
    f.flooded[a] = 1; f.flooded[b] = 1; f.flooded[lone] = 1;
    f.meanFlow[a] = f.meanFlow[b] = 1.0f;
    f.riverFlow[a] = 3.0f; f.riverFlow[b] = 5.0f;   // threshold = 2 * max(1, 0.5) = 2 -> ratios 1.5, 2.5
    w.Restore(f, w.sim.Basins());
    const Json::Value r = BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::Floods), HydroFindInputs());
    ASSERT_TRUE(r["success"].asBool());
    EXPECT_EQ("floods", r["kind"].asString());
    EXPECT_EQ(2u, r["count"].asUInt());
    ASSERT_EQ(2u, r["floods"].size());
    EXPECT_FALSE(r.isMember("truncated"));
    EXPECT_EQ(2u, r["floods"][0]["size"].asUInt());        // largest first
    EXPECT_EQ(b, r["floods"][0]["anchor"].asUInt());       // highest ratio
    EXPECT_NEAR(2.5, r["floods"][0]["peakRatio"].asDouble(), 1e-5);
    EXPECT_EQ(1u, r["floods"][1]["size"].asUInt());
    EXPECT_EQ(lone, r["floods"][1]["anchor"].asUInt());
}

TEST(HydrologyFindQueries, FindFloodsMinSizeFiltersSmallSets)
{
    ExplainWorld w; w.Build();
    HydrologyFields f = w.sim.Fields();
    f.flooded[kLandCell] = 1;
    w.Restore(f, w.sim.Basins());
    HydroFindInputs in; in.floodMinSize = 2;
    const Json::Value r = BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::Floods), in);
    EXPECT_EQ(0u, r["count"].asUInt());
    EXPECT_EQ(0u, r["floods"].size());
}

TEST(HydrologyFindQueries, FindDryRiversListsPlantedReach)
{
    ExplainWorld w; w.Build();
    ASSERT_GT(w.p.riverLowFlowFraction, 0.0f);
    HydrologyFields f = w.sim.Fields();
    const uint32_t a = std::min(kRiverCell, w.riverDown), b = std::max(kRiverCell, w.riverDown);
    f.meanFlow[a] = f.meanFlow[b] = 1.0f;        // above flood.min_flow 0.5
    f.riverFlow[a] = f.riverFlow[b] = 0.0f;      // dry
    w.Restore(f, w.sim.Basins());
    std::vector<uint32_t> region(kN, 7);
    HydroFindInputs in; in.dryMinCells = 2; in.regionOf = region.data();
    const Json::Value r = BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::DryRivers), in);
    ASSERT_TRUE(r["success"].asBool());
    ASSERT_EQ(1u, r["dryRivers"].size());
    EXPECT_EQ(2u, r["dryRivers"][0]["size"].asUInt());
    EXPECT_EQ(a, r["dryRivers"][0]["anchor"].asUInt());
    EXPECT_EQ(7u, r["dryRivers"][0]["region"].asUInt());
    in.dryMinCells = 3;
    EXPECT_EQ(0u, BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::DryRivers), in)["count"].asUInt());
}

TEST(HydrologyFindQueries, FindRecordsReportsTheLiveTracker)
{
    ExplainWorld w; w.Build();
    CoW::Hydrology::LakeRecordTracker tracker;
    CoW::Hydrology::LakeRecordConfig cfg;
    Dia::Core::Containers::DynamicArray<CoW::Hydrology::LakeRecord> out;
    const float cap[3] = { 90.0f, 90.0f, 90.0f };
    const float wk1[3] = { 8.0f, 8.0f, 8.0f };
    const float wk2[3] = { 8.5f, 7.5f, 8.0f };
    tracker.Detect(out, wk1, cap, 3, cfg);
    tracker.Detect(out, wk2, cap, 3, cfg);
    HydroFindInputs in; in.records = &tracker;
    const Json::Value r = BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::Records), in);
    ASSERT_TRUE(r["success"].asBool());
    EXPECT_EQ(3u, r["count"].asUInt());
    ASSERT_EQ(3u, r["records"].size());
    EXPECT_EQ(0u, r["records"][0]["basin"].asUInt());
    EXPECT_NEAR(8.5, r["records"][0]["high"].asDouble(), 1e-6);
    EXPECT_NEAR(8.0, r["records"][0]["low"].asDouble(), 1e-6);
    EXPECT_NEAR(8.0, r["records"][1]["high"].asDouble(), 1e-6);
    EXPECT_NEAR(7.5, r["records"][1]["low"].asDouble(), 1e-6);
}

TEST(HydrologyFindQueries, FindRecordsWithoutATrackerIsAnError)
{
    ExplainWorld w; w.Build();
    const Json::Value r = BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::Records), HydroFindInputs());
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ("kind", r["field"].asString());
}

TEST(HydrologyFindQueries, FindDeepListsDeepCellsWithBasinAndDepth)
{
    ExplainWorld w; w.Build();
    FillBasins(w, 1.0f);
    std::vector<uint32_t> expected;
    for (uint32_t c = 0; c < kN; ++c)
        if (w.sim.Fields().passability[c] == static_cast<uint8_t>(Passability::Deep)) { expected.push_back(c); }
    ASSERT_GE(expected.size(), 2u);
    const Json::Value r = BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::Deep), HydroFindInputs());
    ASSERT_TRUE(r["success"].asBool());
    EXPECT_EQ(expected.size(), r["count"].asUInt());
    ASSERT_EQ(expected.size(), r["deep"].size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        const Json::Value& d = r["deep"][static_cast<Json::ArrayIndex>(i)];
        const uint32_t cell = expected[i];
        EXPECT_EQ(cell, d["cell"].asUInt());
        const uint32_t basin = WorkingBasinOf(w.sim, cell);
        ASSERT_NE(kNoBasin, basin);
        EXPECT_EQ(basin, d["basin"].asUInt());
        const float depth = (w.sim.Basins().level[basin] - w.sim.Terrain().bedElevation[cell]) * w.p.basinDepthScale;
        EXPECT_NEAR(depth, d["depth"].asDouble(), 1e-3);
    }
}

TEST(HydrologyFindQueries, LimitTruncatesAndSaysSo)
{
    ExplainWorld w; w.Build();
    FillBasins(w, 1.0f);
    const Json::Value full = BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::Deep, 200), HydroFindInputs());
    const uint32_t total = full["count"].asUInt();
    ASSERT_GE(total, 2u);
    EXPECT_FALSE(full.isMember("truncated"));
    EXPECT_EQ(total, full["deep"].size());

    const Json::Value one = BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::Deep, 1), HydroFindInputs());
    EXPECT_EQ(1u, one["deep"].size());
    EXPECT_EQ(total, one["count"].asUInt());
    ASSERT_TRUE(one.isMember("truncated"));
    EXPECT_TRUE(one["truncated"].asBool());
    EXPECT_EQ(1u, one["limit"].asUInt());
    EXPECT_EQ(full["deep"][0]["cell"].asUInt(), one["deep"][0]["cell"].asUInt());
    EXPECT_LT(ReplySize(one), kReplyCap);
    EXPECT_LT(ReplySize(full), kReplyCap);
}

TEST(HydrologyFindQueries, FloodListAtLimit200StaysUnderTheCap)
{
    // Plant many isolated flooded cells (every third cell of every other row: never adjacent) and ask for the maximum.
    ExplainWorld w; w.Build();
    HydrologyFields f = w.sim.Fields();
    for (uint32_t c = 0; c < kN; c += 3) { if ((c / kW) % 2 == 0) f.flooded[c] = 1; }
    w.Restore(f, w.sim.Basins());
    const Json::Value r = BuildFindReply(w.sim, w.p, FindCmd(HydrologyFindKind::Floods, 200), HydroFindInputs());
    ASSERT_TRUE(r["success"].asBool());
    EXPECT_LE(r["floods"].size(), 200u);
    EXPECT_LT(ReplySize(r), kReplyCap);
}

TEST(HydrologyFindQueries, UninitialisedSimulationIsAnError)
{
    HydrologySimulation sim;
    const HydrologyParameters p = MakeTestParameters(T::ShippedBiomeRegistry());
    EXPECT_FALSE(BuildStateReply(sim, p, StateCmd(), HydroStateInputs())["success"].asBool());
    EXPECT_FALSE(BuildBasinsReply(sim, p, BasinsCmd())["success"].asBool());
    EXPECT_FALSE(BuildFindReply(sim, p, FindCmd(HydrologyFindKind::Deep), HydroFindInputs())["success"].asBool());
}
}

// Task 17 (AC 20, AC 25). Suite prefix HydrologyBalanceRun.
namespace
{
using namespace Draoi::HexWorld::Hydrology;
using CoW::Hydrology::BalanceRunInput;
using CoW::Hydrology::BalanceRunResult;
using CoW::Hydrology::RunBalance;

struct BalanceWorld
{
    HydrologySimulation sim;
    HydrologyParameters params;
    void Build()
    {
        params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        ASSERT_TRUE(sim.Initialise(MakeLandTerrain(), params, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
        FixedWaterInput driver(kW * kH);
        ASSERT_TRUE(driver.SetConstant(0.6f, 0.7f));
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t k = 0; k < 3; ++k) { sim.Step(params, driver.ForWeek(k), ex); sim.SetCommittedWeek(k); }
    }
};

template <class A>
bool BalSameBits(const Dia::Core::Containers::DynamicArray<A>& a, const Dia::Core::Containers::DynamicArray<A>& b)
{
    return a.Size() == b.Size() && (a.Size() == 0 || std::memcmp(&a[0], &b[0], a.Size() * sizeof(A)) == 0);
}

bool BalSameFields(const HydrologyFields& a, const HydrologyFields& b)
{
    return BalSameBits(a.surfaceWater, b.surfaceWater) && BalSameBits(a.soilMoisture, b.soilMoisture)
        && BalSameBits(a.groundWater, b.groundWater) && BalSameBits(a.riverStore, b.riverStore)
        && BalSameBits(a.riverFlow, b.riverFlow) && BalSameBits(a.meanFlow, b.meanFlow) && BalSameBits(a.ice, b.ice)
        && BalSameBits(a.glacier, b.glacier) && BalSameBits(a.openWater, b.openWater)
        && BalSameBits(a.inundatedWeeks, b.inundatedWeeks) && BalSameBits(a.exposedWeeks, b.exposedWeeks)
        && BalSameBits(a.snowYears, b.snowYears) && BalSameBits(a.lowFlowWeeks, b.lowFlowWeeks)
        && BalSameBits(a.glacierWeeks, b.glacierWeeks) && BalSameBits(a.glacierFreeWeeks, b.glacierFreeWeeks)
        && BalSameBits(a.glacierEligible, b.glacierEligible) && BalSameBits(a.flooded, b.flooded)
        && BalSameBits(a.passability, b.passability);
}

BalanceRunInput Wet() { BalanceRunInput i; i.waterToGround = 0.6f; i.temperature = 0.7f; return i; }

TEST(HydrologyBalanceRun, WeeksOutsideOneToFourAreRejectedNamingWeeks)
{
    BalanceWorld w; w.Build();
    for (uint32_t bad : {0u, 5u, 52u})
    {
        const BalanceRunResult r = RunBalance(w.sim, w.params, bad, Wet());
        EXPECT_FALSE(r.ok) << bad;
        EXPECT_STREQ("weeks", r.field) << bad;
        EXPECT_NE(nullptr, std::strstr(r.error, "weeks")) << bad;
    }
}

TEST(HydrologyBalanceRun, WeeksOneAndFourAreAccepted)
{
    BalanceWorld w; w.Build();
    const BalanceRunResult one = RunBalance(w.sim, w.params, 1, Wet());
    ASSERT_TRUE(one.ok);
    EXPECT_EQ(1u, one.weeks);
    const BalanceRunResult four = RunBalance(w.sim, w.params, 4, Wet());
    ASSERT_TRUE(four.ok);
    EXPECT_EQ(4u, four.weeks);
}

TEST(HydrologyBalanceRun, WorstErrorBelowToleranceAndMatchesPerWeekList)
{
    BalanceWorld w; w.Build();
    const BalanceRunResult r = RunBalance(w.sim, w.params, 4, Wet());
    ASSERT_TRUE(r.ok);
    double worst = 0.0;
    for (uint32_t k = 0; k < r.weeks; ++k) worst = std::max(worst, std::fabs(r.weekError[k]));
    EXPECT_EQ(worst, r.worstError);
    EXPECT_LT(r.worstError, 1e-3);
    EXPECT_GT(r.finalStores.in, 0.0);
    EXPECT_TRUE(r.finalStores.largestTreeNodesKnown);
    EXPECT_EQ(r.weekError[3], r.finalStores.error);
}

TEST(HydrologyBalanceRun, MatchesAnIndependentStepOfTheSameState)
{
    BalanceWorld w; w.Build();
    BalanceWorld ref; ref.Build();
    FixedWaterInput driver(kW * kH);
    ASSERT_TRUE(driver.SetConstant(0.6f, 0.7f));
    Dia::ParallelExecutor::SerialExecutor ex;
    ref.sim.Step(ref.params, driver.ForWeek(0), ex);
    const BalanceRunResult r = RunBalance(w.sim, w.params, 1, Wet());
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(ref.sim.LastTotals().error, r.weekError[0]);
    EXPECT_EQ(ref.sim.LastTotals().storage, r.finalStores.storage);
}

TEST(HydrologyBalanceRun, CommittedAndWorkingStateByteIdenticalAfterwards)
{
    BalanceWorld w; w.Build();
    const HydrologyFields fields = w.sim.Fields();
    const HydrologyFields working = w.sim.WorkingFields();
    const BasinState basins = w.sim.Basins();
    const WaterTotals totals = w.sim.LastTotals();
    const uint64_t week = w.sim.CommittedWeek();
    const Dia::Core::Containers::DynamicArray<uint8_t> biome(w.sim.Terrain().biome);
    const BalanceRunResult r = RunBalance(w.sim, w.params, 4, Wet());
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(BalSameFields(fields, w.sim.Fields()));
    EXPECT_TRUE(BalSameFields(working, w.sim.WorkingFields()));
    EXPECT_TRUE(BalSameBits(basins.volume, w.sim.Basins().volume));
    EXPECT_TRUE(BalSameBits(basins.iceFraction, w.sim.Basins().iceFraction));
    EXPECT_TRUE(BalSameBits(biome, w.sim.Terrain().biome));
    EXPECT_EQ(0, std::memcmp(&totals, &w.sim.LastTotals(), sizeof(WaterTotals)));
    EXPECT_EQ(week, w.sim.CommittedWeek());
    EXPECT_FALSE(w.sim.IsStepInFlight());
}

TEST(HydrologyBalanceRun, UninitialisedSimulationAndBadInputAreErrors)
{
    HydrologySimulation sim;
    const HydrologyParameters p = MakeTestParameters(T::ShippedBiomeRegistry());
    const BalanceRunResult a = RunBalance(sim, p, 2, Wet());
    EXPECT_FALSE(a.ok);
    EXPECT_STREQ("simulation", a.field);
    BalanceWorld w; w.Build();
    BalanceRunInput bad = Wet(); bad.temperature = 2.0f;
    const BalanceRunResult b = RunBalance(w.sim, w.params, 2, bad);
    EXPECT_FALSE(b.ok);
    EXPECT_STREQ("input", b.field);
}
}

// Task 22 (AC 8, AC 22). Suite prefix HydrologyCellDetails. Reuses ExplainWorld above.
#include <World/Hydrology/Debug/HydrologyCellDetails.h>
#include <World/Hydrology/Debug/HydrologyLayerSource.h>
#include <Shared/WorldSimNames.h>
#ifdef DIA_DEBUG
#include <World/Hydrology/Debug/HydrologyFieldOffer.h>
#include <DraoiHexWorldView/HexWorldView.h>
#include <DiaCellLayers/Testing/CellLayerTestSupport.h>
#include <DiaCellLayers/Testing/FakeMirrorRegistrar.h>
#include <memory>
#endif

namespace
{
using Dia::CellLayers::CellDetailBuilder;
using Dia::CellLayers::CellDetailResult;
using Dia::CellLayers::CellDetailRowKind;
using CoW::Hydrology::HydrologyCellDetails;
using CoW::Hydrology::HydrologyExplainInputs;
using CoW::Hydrology::IHydrologyExplainSource;

class FakeExplainSource : public IHydrologyExplainSource
{
public:
    bool Inputs(HydrologyExplainInputs& out) const override
    {
        if (!ready) return false;
        out.sim = sim;
        out.params = params;
        return true;
    }
    bool ready = true;
    const HydrologySimulation* sim = nullptr;
    const HydrologyParameters* params = nullptr;
};

uint32_t CountKind(const CellDetailResult& r, CellDetailRowKind k)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < r.Count(); ++i) if (r.At(i).kind == k) ++n;
    return n;
}

TEST(HydrologyCellDetails, OneCellGivesValueRowsThroughTheHydroKeysAndTextRows)   // AC 8
{
    ExplainWorld w; w.Build();
    StepWeeks(w, 2);
    FakeExplainSource src; src.sim = &w.sim; src.params = &w.p;
    HydrologyCellDetails d(src);
    CellDetailResult result;
    CellDetailBuilder b(result, nullptr);
    d.Build(kRiverCell, b);
    EXPECT_LE(result.Count(), CellDetailBuilder::kMaxRowsPerProvider);
    EXPECT_FALSE(result.Truncated());
    EXPECT_EQ(6u, CountKind(result, CellDetailRowKind::Value));
    EXPECT_GT(CountKind(result, CellDetailRowKind::Text), 0u);
    const Dia::Core::StringCRC flow(CoW::World::LayerSchemaKey(CoW::World::kHydro, "river_flow").c_str());
    bool found = false;
    const HydroCellExplanation e = ExplainHydroCell(w.sim, w.p, kRiverCell);
    for (uint32_t i = 0; i < result.Count(); ++i)
    {
        const Dia::CellLayers::CellDetailRow& row = result.At(i);
        if (row.kind == CellDetailRowKind::Value && row.schemaKey == flow) { found = true; EXPECT_EQ(e.riverFlow, row.value); }
    }
    EXPECT_TRUE(found);
}

TEST(HydrologyCellDetails, TextRowsEqualTheStateReplyRowsForTheCell)   // AC 22
{
    ExplainWorld w; w.Build();
    StepWeeks(w, 2);
    FakeExplainSource src; src.sim = &w.sim; src.params = &w.p;
    HydrologyCellDetails d(src);
    CellDetailResult result;
    CellDetailBuilder b(result, nullptr);
    d.Build(kRiverCell, b);
    HydrologyCommand c = StateCmd(); c.hasCell = true; c.cell = kRiverCell;
    const Json::Value r = BuildStateReply(w.sim, w.p, c, HydroStateInputs());
    ASSERT_TRUE(r["success"].asBool());
    ASSERT_GT(r["rows"].size(), 0u);
    uint32_t j = 0;
    for (uint32_t i = 0; i < result.Count(); ++i)
    {
        const Dia::CellLayers::CellDetailRow& row = result.At(i);
        if (row.kind != CellDetailRowKind::Text) continue;
        ASSERT_LT(j, r["rows"].size());
        EXPECT_EQ(r["rows"][j]["label"].asString(), std::string(row.label.AsCStr()));
        EXPECT_EQ(r["rows"][j]["text"].asString(), std::string(row.text.AsCStr()));
        ++j;
    }
    EXPECT_EQ(r["rows"].size(), j);
}

TEST(HydrologyCellDetails, UnavailableSourceOrBadCellGivesNoRows)
{
    ExplainWorld w; w.Build();
    FakeExplainSource src; src.sim = &w.sim; src.params = &w.p;
    HydrologyCellDetails d(src);
    {
        CellDetailResult r; CellDetailBuilder b(r, nullptr);
        d.Build(kN, b);
        EXPECT_EQ(0u, r.Count());
    }
    {
        CellDetailResult r; CellDetailBuilder b(r, nullptr);
        d.Build(0xFFFFFFFFu, b);   // the "none" cell
        EXPECT_EQ(0u, r.Count());
    }
    src.ready = false;
    {
        CellDetailResult r; CellDetailBuilder b(r, nullptr);
        d.Build(kRiverCell, b);
        EXPECT_EQ(0u, r.Count());
    }
    src.ready = true;
    HydrologySimulation empty;
    src.sim = &empty;
    {
        CellDetailResult r; CellDetailBuilder b(r, nullptr);
        d.Build(kRiverCell, b);
        EXPECT_EQ(0u, r.Count());
    }
}

#ifdef DIA_DEBUG
TEST(HydrologyCellDetails, RegistersInARealHexWorldViewAndReturnsRowsForTheSelectedCell)
{
    using namespace Draoi::HexWorld;
    ExplainWorld w; w.Build();
    StepWeeks(w, 1);
    CoW::Hydrology::HydrologyLayerSource layers;
    layers.CaptureFrom(w.sim);
    CoW::Hydrology::HydrologyFieldOffer offer{ layers };
    offer.SetDimensions({ kW, kH });
    FakeExplainSource src; src.sim = &w.sim; src.params = &w.p;
    HydrologyCellDetails details(src);
    EXPECT_STREQ("Hydrology detail", HydrologyCellDetails::kViewProviderName);

    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    Dia::CellLayers::Testing::FakeMirrorRegistrar registrar;
    Dia::CellLayers::Testing::FakePuId() = 1;
    HexWorldView::Deps dep;
    dep.registry = &registry;
    dep.cellField = &cellField;
    dep.registrar = &registrar;
    dep.sources.push_back({ &offer, "Hydrology" });
    Json::Value cfg, field(Json::objectValue), fields(Json::arrayValue);
    field["id"] = "hydro.river_flow";
    fields.append(field);
    cfg["fields"] = fields;
    dep.config = HexWorldViewConfig::LoadFromJson(cfg, "hydrology_view.json", dep.sources.data(),
        static_cast<uint32_t>(dep.sources.size()), nullptr, HexWorldViewConfig::DefaultReservedKeys());
    dep.defaultLayerId = "hydro.river_flow";
    dep.windowSize = []() { return Dia::Maths::Vector2D(1280.0f, 720.0f); };
    dep.getCamera = [](float& x, float& y, float& z) { x = 0; y = 0; z = 1; };
    dep.setCamera = [](float, float, float) {};
    dep.readInput = [](HexWorldView::InputSnapshot&) { return false; };
    auto view = std::make_unique<HexWorldView>(dep);
    ASSERT_TRUE(view->Build());
    ASSERT_TRUE(details.AddTo(*view));
    ASSERT_TRUE(view->SelectCell(static_cast<int>(kRiverCell % kW), static_cast<int>(kRiverCell / kW)));

    CellDetailResult result;
    uint32_t cell = 0;
    ASSERT_TRUE(Dia::CellLayers::ShouldRunProviders(registry.SelectionView(&view->Grid().Desc()), true, cell));
    EXPECT_EQ(kRiverCell, cell);
    registry.Details().Build(&view->Grid().Desc(), cell, nullptr, result);
    bool hasSection = false;
    for (uint32_t i = 0; i < result.Count(); ++i)
        if (result.At(i).kind == CellDetailRowKind::Section && std::string(result.At(i).label.AsCStr()) == "Hydrology detail") hasSection = true;
    EXPECT_TRUE(hasSection);
    EXPECT_GT(CountKind(result, CellDetailRowKind::Value), 0u);
    EXPECT_GT(CountKind(result, CellDetailRowKind::Text), 0u);
    view->Teardown();
}
#endif
}
