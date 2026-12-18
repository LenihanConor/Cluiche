// A5 Hydrology-Debug task 32 (exhaustive test pass): edge cases for the pure debug pieces on degenerate worlds.
// Empty and one-cell grids, worlds with no basins, lakes-only worlds, paging exactly at the byte budget and ice above 1.
// Suite prefix HydrologyDebugEdges. Detector, command and module edges live beside their suites.
#include "HydrologyStageTestFixture.h"

#include <World/Hydrology/Debug/BalanceRun.h>
#include <World/Hydrology/Debug/BasinFullnessOverlayPlan.h>
#include <World/Hydrology/Debug/ExplainHydroCell.h>
#include <World/Hydrology/Debug/FlowArrowsOverlayPlan.h>
#include <World/Hydrology/Debug/HydroFindQueries.h>
#include <World/Hydrology/Debug/HydrologyCommand.h>
#include <World/Hydrology/Debug/HydrologyLayerSource.h>
#include <World/Hydrology/Debug/InundationOverlayPlan.h>

#include <cstring>
#include <string>
#include <vector>

namespace
{
using namespace Draoi::HexWorld::Hydrology;
using CoW::Hydrology::BuildBasinsReply;
using CoW::Hydrology::BuildFindReply;
using CoW::Hydrology::BuildStateReply;
using CoW::Hydrology::ExplainHydroCell;
using CoW::Hydrology::HydrologyCommand;
using CoW::Hydrology::HydrologyCommandKind;
using CoW::Hydrology::HydrologyFindKind;
using CoW::Hydrology::HydroCellExplanation;
using CoW::Hydrology::HydroFindInputs;
using CoW::Hydrology::HydroStateInputs;

HydrologyCommand StateCmd() { HydrologyCommand c; c.kind = HydrologyCommandKind::State; return c; }
HydrologyCommand BasinsCmd() { HydrologyCommand c; c.kind = HydrologyCommandKind::Basins; return c; }
HydrologyCommand FindCmd(HydrologyFindKind k, uint32_t limit = 50)
{
    HydrologyCommand c; c.kind = HydrologyCommandKind::Find; c.findKind = k; c.limit = limit; return c;
}

size_t ReplySize(const Json::Value& v) { return Json::FastWriter().write(v).size(); }

// The terrain with every biome set to a land biome (biome 0 is not land, so water would not stay in the soil).
HydrologyTerrain Landed(HydrologyTerrain t)
{
    const Draoi::HexWorld::BiomeIndex land = T::B("Biome.Grassland");
    for (uint32_t i = 0; i < t.biome.Size(); ++i) { t.biome[i] = land; }
    return t;
}

struct EdgeWorld
{
    HydrologySimulation sim;
    HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());

    bool Build(const HydrologyTerrain& terrain)
    {
        Dia::Core::Containers::String256 err;
        const bool ok = sim.Initialise(terrain, params, T::ShippedBiomeRegistry(), err);
        EXPECT_TRUE(ok) << err.AsCStr();
        return ok;
    }
    void StepWeeks(uint32_t weeks, float water = 0.6f, float temperature = 0.7f)
    {
        FixedWaterInput driver(sim.Fields().CellCount());
        ASSERT_TRUE(driver.SetConstant(water, temperature));
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t i = 0; i < weeks; ++i) { sim.Step(params, driver.ForWeek(i), ex); }
    }
};

bool HasBasinRow(const HydroCellExplanation& e)
{
    for (uint32_t i = 0; i < e.rowCount; ++i)
    {
        if (std::strncmp(e.rows[i].label, "Basin", 5) == 0 || std::strcmp(e.rows[i].label, "Percent of spill") == 0 ||
            std::strcmp(e.rows[i].label, "Spill cell") == 0) { return true; }
    }
    return false;
}

// ---- overlay plans on empty and one-cell grids -------------------------------------------------------------------------------

TEST(HydrologyDebugEdges, FlowArrowsPlanOnAOneCellGridDrawsOnlyAFlowingNonSinkCell)
{
    CoW::Hydrology::FlowArrowsOverlayPlan plan(1, 1, 10);
    plan.SetConfig(1.0f, 0.05f);
    const float flow[1] = { 3.0f };
    const uint8_t sink[1] = { 6 };
    const uint8_t north[1] = { 1 };
    EXPECT_TRUE(plan.Update(1, flow, sink));
    EXPECT_EQ(0u, plan.PrimitiveCount());   // a sink has no direction to draw
    EXPECT_TRUE(plan.Update(2, flow, north));
    ASSERT_EQ(1u, plan.PrimitiveCount());
    EXPECT_EQ(0u, plan.Plan()[0u].cell);
    EXPECT_EQ(1u, plan.Plan()[0u].direction);
    EXPECT_FLOAT_EQ(1.0f, plan.Plan()[0u].magnitude);   // clamped
    EXPECT_FALSE(plan.Truncated());
}

TEST(HydrologyDebugEdges, BasinFullnessPlanOnAnEmptyGridWithABasinListIsEmptyAndSafe)
{
    CoW::Hydrology::BasinFullnessOverlayPlan plan(0, 0, 10);
    const uint32_t cells[1] = { 0 };
    CoW::Hydrology::BasinFullnessInput in;
    in.cells = cells;
    in.cellCount = 1;
    in.volume = 1.0f;
    in.capacity = 2.0f;
    EXPECT_TRUE(plan.Update(1, &in, 1));
    EXPECT_EQ(0u, plan.PrimitiveCount());   // every cell is outside a 0 x 0 grid
    EXPECT_FALSE(plan.Truncated());
}

// ---- queries, explain and balance on a world with no basins -----------------------------------------------------------------

TEST(HydrologyDebugEdges, NoBasinsWorldAnswersEveryQueryWithZeroesAndNoBasinRows)
{
    EdgeWorld w;
    ASSERT_TRUE(w.Build(Landed(TestGridDetail::Blank())));
    ASSERT_EQ(0u, w.sim.WorkingBasins().Size());
    w.StepWeeks(3);

    const Json::Value state = BuildStateReply(w.sim, w.params, StateCmd(), HydroStateInputs());
    ASSERT_TRUE(state["success"].asBool()) << state.toStyledString();
    EXPECT_EQ(0u, state["basinCount"].asUInt());
    EXPECT_FALSE(state["basinsFromLakesOnly"].asBool());

    const Json::Value list = BuildBasinsReply(w.sim, w.params, BasinsCmd());
    ASSERT_TRUE(list["success"].asBool()) << list.toStyledString();
    EXPECT_EQ(0u, list["count"].asUInt());
    EXPECT_EQ(0u, list["basins"].size());
    EXPECT_FALSE(list.isMember("next"));

    HydrologyCommand one = BasinsCmd();
    one.hasBasin = true;
    one.basin = 0;   // the first id is already one past the last when there are none
    const Json::Value bad = BuildBasinsReply(w.sim, w.params, one);
    EXPECT_FALSE(bad["success"].asBool());
    EXPECT_EQ("id", bad["field"].asString());

    HydrologyCommand paged = BasinsCmd();
    paged.cursor = 5;   // a cursor past the end of an empty list is an empty page, not a crash
    EXPECT_TRUE(BuildBasinsReply(w.sim, w.params, paged)["success"].asBool());

    for (HydrologyFindKind kind : { HydrologyFindKind::Floods, HydrologyFindKind::DryRivers, HydrologyFindKind::Deep })
    {
        const Json::Value r = BuildFindReply(w.sim, w.params, FindCmd(kind), HydroFindInputs());
        ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
        EXPECT_EQ(0u, r["count"].asUInt());
        EXPECT_FALSE(r.isMember("truncated"));
    }

    for (uint32_t c = 0; c < w.sim.Fields().CellCount(); c += 7)
    {
        const HydroCellExplanation e = ExplainHydroCell(w.sim, w.params, c);
        ASSERT_TRUE(e.valid) << c;
        EXPECT_FALSE(e.inBasin) << c;
        EXPECT_FALSE(HasBasinRow(e)) << c;
        EXPECT_LE(e.rowCount, 64u);
    }

    CoW::Hydrology::BalanceRunInput in;
    in.waterToGround = 0.3f;
    in.temperature = 0.6f;
    const CoW::Hydrology::BalanceRunResult run = CoW::Hydrology::RunBalance(w.sim, w.params, 2, in);
    EXPECT_TRUE(run.ok) << run.error;
}

// ---- lakes-only world ------------------------------------------------------------------------------------------------------

TEST(HydrologyDebugEdges, LakesOnlyWorldReportsTheFlagListsItsLakesAndFindsDeepWater)
{
    EdgeWorld w;
    ASSERT_TRUE(w.Build(Landed(MakeLakesOnlyWorld())));
    ASSERT_TRUE(w.sim.Terrain().basinsFromLakesOnly);
    ASSERT_GE(w.sim.WorkingBasins().Size(), 2u);
    w.StepWeeks(2);

    const Json::Value state = BuildStateReply(w.sim, w.params, StateCmd(), HydroStateInputs());
    ASSERT_TRUE(state["success"].asBool()) << state.toStyledString();
    EXPECT_TRUE(state["basinsFromLakesOnly"].asBool());
    EXPECT_EQ(w.sim.WorkingBasins().Size(), state["basinCount"].asUInt());

    const Json::Value list = BuildBasinsReply(w.sim, w.params, BasinsCmd());
    ASSERT_TRUE(list["success"].asBool());
    for (Json::ArrayIndex i = 0; i < list["basins"].size(); ++i) { EXPECT_TRUE(list["basins"][i]["isLake"].asBool()) << i; }

    const Json::Value deep = BuildFindReply(w.sim, w.params, FindCmd(HydrologyFindKind::Deep), HydroFindInputs());
    ASSERT_TRUE(deep["success"].asBool());
    uint32_t expected = 0;
    for (uint32_t c = 0; c < w.sim.Fields().CellCount(); ++c)
    {
        expected += w.sim.Fields().passability[c] == static_cast<uint8_t>(Passability::Deep) ? 1u : 0u;
    }
    EXPECT_EQ(expected, deep["count"].asUInt());
    EXPECT_GT(expected, 0u);
}

// ---- one-cell and empty worlds ---------------------------------------------------------------------------------------------

TEST(HydrologyDebugEdges, OneCellWorldAnswersQueriesAndExplainsTheOnlyCell)
{
    EdgeWorld w;
    ASSERT_TRUE(w.Build(Landed(TestGridDetail::BlankSized(1, 1))));
    w.StepWeeks(2);
    ASSERT_EQ(1u, w.sim.Fields().CellCount());

    const Json::Value state = BuildStateReply(w.sim, w.params, StateCmd(), HydroStateInputs());
    ASSERT_TRUE(state["success"].asBool()) << state.toStyledString();
    EXPECT_EQ(1u, state["cellCount"].asUInt());

    HydrologyCommand cell = StateCmd();
    cell.hasCell = true;
    cell.cell = 0;
    const Json::Value one = BuildStateReply(w.sim, w.params, cell, HydroStateInputs());
    EXPECT_TRUE(one["success"].asBool()) << one.toStyledString();
    EXPECT_GT(one["rows"].size(), 0u);
    cell.cell = 1;
    const Json::Value past = BuildStateReply(w.sim, w.params, cell, HydroStateInputs());
    EXPECT_FALSE(past["success"].asBool());
    EXPECT_EQ("cell", past["field"].asString());

    EXPECT_TRUE(ExplainHydroCell(w.sim, w.params, 0).valid);
    EXPECT_FALSE(ExplainHydroCell(w.sim, w.params, 1).valid);
    for (HydrologyFindKind kind : { HydrologyFindKind::Floods, HydrologyFindKind::DryRivers, HydrologyFindKind::Deep })
    {
        const Json::Value r = BuildFindReply(w.sim, w.params, FindCmd(kind), HydroFindInputs());
        EXPECT_TRUE(r["success"].asBool()) << r.toStyledString();
        EXPECT_EQ(0u, r["count"].asUInt());
    }
    EXPECT_TRUE(CoW::Hydrology::RunBalance(w.sim, w.params, 1, CoW::Hydrology::BalanceRunInput()).ok);
}

TEST(HydrologyDebugEdges, AnUninitialisedAndAnEmptyLayerSourceAreSafeToQuery)
{
    CoW::Hydrology::HydrologyLayerSource source;
    EXPECT_EQ(0u, source.CellCount());
    EXPECT_EQ(nullptr, source.Field(CoW::Hydrology::HydrologyField::Ice));

    const HydrologySimulation fresh;
    const HydrologyParameters p = MakeTestParameters(T::ShippedBiomeRegistry());
    EXPECT_FALSE(BuildStateReply(fresh, p, StateCmd(), HydroStateInputs())["success"].asBool());
    EXPECT_FALSE(ExplainHydroCell(fresh, p, 0).valid);
    EXPECT_FALSE(CoW::Hydrology::RunBalance(fresh, p, 1, CoW::Hydrology::BalanceRunInput()).ok);
}

// ---- paging exactly at the byte budget (AC 23) -----------------------------------------------------------------------------

TEST(HydrologyDebugEdges, BasinsPageExactlyAtTheByteBudgetFitsOneByteLessSplits)
{
    EdgeWorld w;
    ASSERT_TRUE(w.Build(Landed(MakeTwoLakesDryBasinRiver())));
    const uint32_t count = w.sim.WorkingBasins().Size();
    ASSERT_GE(count, 2u);

    // The reply charges each entry its compact JSON size plus one separator byte; sum them for the whole list.
    const Json::Value all = BuildBasinsReply(w.sim, w.params, BasinsCmd());
    ASSERT_TRUE(all["success"].asBool());
    ASSERT_EQ(count, all["basins"].size());
    size_t exact = 0;
    for (Json::ArrayIndex i = 0; i < all["basins"].size(); ++i) { exact += ReplySize(all["basins"][i]) + 1; }

    const Json::Value fits = BuildBasinsReply(w.sim, w.params, BasinsCmd(), static_cast<uint32_t>(exact));
    EXPECT_EQ(count, fits["basins"].size());
    EXPECT_FALSE(fits.isMember("next")) << "a budget that exactly holds the list leaves nothing for a next page";

    const Json::Value split = BuildBasinsReply(w.sim, w.params, BasinsCmd(), static_cast<uint32_t>(exact - 1));
    EXPECT_EQ(count - 1, split["basins"].size());
    ASSERT_TRUE(split.isMember("next"));
    EXPECT_EQ(count - 1, split["next"]["from"].asUInt());

    HydrologyCommand rest = BasinsCmd();
    rest.cursor = split["next"]["from"].asUInt();
    const Json::Value tail = BuildBasinsReply(w.sim, w.params, rest, static_cast<uint32_t>(exact - 1));
    EXPECT_EQ(1u, tail["basins"].size());
    EXPECT_FALSE(tail.isMember("next"));
    EXPECT_EQ(all["basins"][count - 1], tail["basins"][0u]);

    // The production budget keeps the whole reply under the sim-hosted payload cap.
    EXPECT_LT(ReplySize(all), 16384u);
}

// ---- ice above 1 (the spec's "unbounded ice, clamped for display") ---------------------------------------------------------

// `ice` per cell is unbounded: the layer source copies the committed value exactly (AC 2) and the legend's sidecar max (1)
// does the display clamp. A basin's iceFraction is a fraction: the pipeline clamps it at every step.
TEST(HydrologyDebugEdges, CellIceAboveOneIsCopiedExactlyAndABasinIceFractionAboveOneIsClampedByTheNextStep)
{
    EdgeWorld w;
    ASSERT_TRUE(w.Build(Landed(MakeTwoLakesDryBasinRiver())));
    ASSERT_GE(w.sim.WorkingBasins().Size(), 1u);
    HydrologyFields fields = w.sim.Fields();
    BasinState basins = w.sim.Basins();
    fields.ice[5] = 3.0f;
    basins.iceFraction[0] = 3.0f;
    ASSERT_TRUE(w.sim.RestoreCommitted(0, fields, basins, w.sim.Terrain().biome));

    CoW::Hydrology::HydrologyLayerSource source;
    source.CaptureFrom(w.sim);
    ASSERT_NE(nullptr, source.Field(CoW::Hydrology::HydrologyField::Ice));
    EXPECT_FLOAT_EQ(3.0f, source.Field(CoW::Hydrology::HydrologyField::Ice)[5]);   // exactly the committed value

    // The explain row for the cell is the committed number, not a crash or a negative.
    const HydroCellExplanation cellRows = ExplainHydroCell(w.sim, w.params, 5);
    ASSERT_TRUE(cellRows.valid);
    EXPECT_GT(cellRows.rowCount, 0u);

    w.StepWeeks(1);
    for (uint32_t b = 0; b < w.sim.Basins().iceFraction.Size(); ++b)
    {
        EXPECT_GE(w.sim.Basins().iceFraction[b], 0.0f) << b;
        EXPECT_LE(w.sim.Basins().iceFraction[b], 1.0f) << b;
    }
    // After the clamp no cell reports a negative open water (the inundation overlay would otherwise get a nonsense mask).
    CoW::Hydrology::InundationOverlayPlan plan(w.sim.Terrain().width, w.sim.Terrain().height, 4000);
    plan.Update(1, w.sim.Fields().openWater.Size() > 0 ? &w.sim.Fields().openWater[0] : nullptr);
    for (uint32_t c = 0; c < w.sim.Fields().CellCount(); ++c) { EXPECT_GE(w.sim.Fields().openWater[c], 0.0f) << c; }
}

TEST(HydrologyDebugEdges, InundationPlanTreatsNegativeAndZeroOpenWaterAsDry)
{
    // A fully frozen basin cell (openWater 0) and an over-frozen one (1 - 3 = -2) must both draw nothing.
    CoW::Hydrology::InundationOverlayPlan plan(2, 2, 100);
    const float openWater[4] = { 0.0f, -2.0f, 0.25f, 1.0f };
    plan.Update(1, openWater);
    EXPECT_EQ(2u, plan.FillCount());
    for (uint32_t i = 0; i < plan.PrimitiveCount(); ++i)
    {
        if (plan.Plan()[i].kind == CoW::Hydrology::InundationPrimitive::Kind::Fill)
        {
            EXPECT_TRUE(plan.Plan()[i].cell == 2u || plan.Plan()[i].cell == 3u) << plan.Plan()[i].cell;
        }
    }
}
}
