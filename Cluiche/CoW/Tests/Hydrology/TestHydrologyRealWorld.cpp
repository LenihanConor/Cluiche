// Hydrology real-world ingest (hydrology-module plan row 25): the SHIPPED baked worlds (coast_range, dry_interior) and an
// exported-then-reimported generated world go through BuildHydrologyTerrain, HydrologySimulation::Initialise and
// HydrologyModule (ACs 6, 7, 8 on real data).
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaMessageBus/Bus.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldTerrain/WorldJson.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/Hydrology/HydrologyTerrainBuilder.h>
#include <World/WorldGen/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <World/WorldGen/Testing/WorldJsonTestWorlds.h>
#include <World/WorldGen/WorldGenerationMessages.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using Dia::ApplicationFlow::StartResult;
using Dia::Core::StringCRC;
using Dia::Core::Containers::String256;
using Dia::Observation::Health::HealthStatus;
using Draoi::HexWorld::Cell;
using Draoi::HexWorld::WaterSource;
using Draoi::HexWorld::WorldCellFields;
using Draoi::HexWorld::WorldStructure;
using Draoi::HexWorld::Hydrology::Passability;

// A file under Cluiche/Assets/CoW, found by walking up from this source file to the repo root. Empty when not found.
std::string FindShipped(const char* relative)
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / "Cluiche/Assets/CoW" / relative;
        if (std::filesystem::is_regular_file(candidate, ec)) { return candidate.string(); }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    return std::string();
}

bool ImportText(const std::string& text, WorldStructure& out, std::string& error)
{
    const auto r = Draoi::HexWorld::ImportWorldText(text, CoW::WorldGeneration::Testing::TestImportContext(), out);
    if (!r.ok) { error = r.error.field + ": " + r.error.message; return false; }
    return true;
}

bool LoadBaked(const char* id, WorldStructure& out, std::string& error)
{
    const std::string path = FindShipped((std::string("Global/WorldGen/Baked/") + id + ".wld.json").c_str());
    if (path.empty()) { error = std::string("baked world not found: ") + id; return false; }
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return ImportText(text.str(), out, error);
}

// Terrain-slot fields read off a real world's cells (flow = Cell::downstream, type = Cell::terrain, river = water source);
// `protectedCells` are marked is_protected.
struct WorldFields
{
    std::vector<float> flow, type, river, prot;
    WorldCellFields fields;

    static float Read(const void* ctx, uint32_t cell) { return (*static_cast<const std::vector<float>*>(ctx))[cell]; }
    void Reg(const char* name, const std::vector<float>& v)
    {
        Draoi::HexWorld::FieldReader r{};
        r.getFloat = &Read;
        r.ctx = &v;
        fields.Register(StringCRC("terrain"), StringCRC(name), r);
    }
    WorldFields(const WorldStructure& w, const std::vector<uint32_t>& protectedCells)
    {
        const int n = w.CellCount();
        for (int i = 0; i < n; ++i)
        {
            const Cell& c = w.Cells()[i];
            flow.push_back(static_cast<float>(c.downstream));
            type.push_back(static_cast<float>(c.terrain));
            river.push_back(c.waterSource == WaterSource::River ? 1.0f : 0.0f);
            prot.push_back(0.0f);
        }
        for (uint32_t p : protectedCells) { prot[p] = 1.0f; }
        Reg("flow_direction", flow); Reg("terrain_type", type); Reg("is_river", river); Reg("is_protected", prot);
    }
};

bool BuildFromWorld(const WorldStructure& w, HydrologyTerrain& out, String256& err, const std::vector<uint32_t>& prot = {})
{
    WorldFields f(w, prot);
    return CoW::Hydrology::BuildHydrologyTerrain(w, f.fields, T::ShippedBiomeRegistry(), nullptr, out, err);
}

bool Initialises(const HydrologyTerrain& t, String256& err)
{
    HydrologySimulation sim;
    return sim.Initialise(t, Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry()), T::ShippedBiomeRegistry(), err);
}

// Cells of every lake basin in the table.
std::vector<uint32_t> LakeCells(const HydrologyTerrain& t)
{
    std::vector<uint32_t> cells;
    for (uint32_t b = 0; b < t.basins.Size(); ++b)
    {
        const auto& r = t.basins[b];
        if (!r.isLake) { continue; }
        for (uint32_t k = 0; k < r.cellCount; ++k) { cells.push_back(t.basinCells[r.firstCell + k]); }
    }
    return cells;
}

const char* const kBakedIds[] = { "coast_range", "dry_interior" };

// Serves a real world to the module through the same builder the shipped source uses.
class RealWorldSource : public CoW::Hydrology::IHydrologyWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, HydrologyTerrain& terrain, String256& err) override
    {
        ++calls;
        if (!BuildFromWorld(world, terrain, err, protectedCells)) { return false; }
        view.present = true;
        view.width = static_cast<uint32_t>(terrain.width);
        view.height = static_cast<uint32_t>(terrain.height);
        return true;
    }
    WorldStructure world;
    std::vector<uint32_t> protectedCells;
    uint32_t calls = 0;
};

class RealProbe : public CoW::HydrologyModule
{
public:
    explicit RealProbe(const StringCRC& id) : CoW::HydrologyModule(id) {}
    StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

struct RealHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

struct RealRig
{
    explicit RealRig(uint32_t cellCount)
        : harness(WsTest::Config("hydro", 7, true))
        , module(StringCRC("HydrologyModule"))
        , fixed(cellCount)
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::HydrologyUpdated, 4>();
        failedWatcher = bus.Subscribe<CoW::WorldGenerationFailed>(StringCRC("HydrologyRealFailedWatcher"),
                                                                  [this](const CoW::WorldGenerationFailed&) { ++failedSeen; });
        CoW::HydrologyModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &source;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.SetBiomeRegistry(&T::ShippedBiomeRegistry());
        module.GetStage().SetParametersForTest(params);
        module.GetStage().SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kSynchronous);
        fixed.SetConstant(0.2f, 0.5f);
        module.SetFixedInput(fixed);
    }
    ~RealRig() { module.CallStop(); }

    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
    }
    void Step(uint64_t day)
    {
        auto& stage = module.GetStage();
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
        bus.Update();
    }

    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    WsTest::Harness harness;
    RealProbe module;
    Dia::MessageBus::Bus bus;
    RealWorldSource source;
    RealHold hold;
    FixedWaterInput fixed;
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ParallelExecutor::SerialExecutor exec;
    Dia::MessageBus::BusSubscriptionHandle failedWatcher;
    unsigned failedSeen = 0;
};

constexpr uint32_t kRealCauseInit = static_cast<uint32_t>(CoW::Hydrology::CauseCode::kInitFailed);
} // namespace

// The shipped baked worlds are version 3 files (re-baked 2026-12-16): they carry the persisted basin table and bed, so they
// import with the flag false and the builder maps both through. Building and Initialise succeed on both.
TEST(HydrologyRealWorld, ShippedBakedWorldsCarryThePersistedTableAndBedAndInitialise)
{
    for (const char* id : kBakedIds)
    {
        SCOPED_TRACE(id);
        WorldStructure w;
        std::string error;
        ASSERT_TRUE(LoadBaked(id, w, error)) << error;
        ASSERT_FALSE(w.basinsFromLakesOnly);
        HydrologyTerrain t;
        String256 err;
        ASSERT_TRUE(BuildFromWorld(w, t, err)) << err.AsCStr();
        EXPECT_FALSE(t.basinsFromLakesOnly);
        EXPECT_TRUE(t.IsConsistent());
        EXPECT_EQ(t.width * t.height, w.CellCount());
        ASSERT_EQ(t.bedElevation.Size(), static_cast<uint32_t>(w.CellCount()));
        for (uint32_t i = 0; i < t.bedElevation.Size(); ++i) { ASSERT_EQ(t.bedElevation[i], w.bedElevation[i]) << i; }
        EXPECT_EQ(t.basins.Size(), static_cast<uint32_t>(w.basins.size()));
        String256 initErr;
        EXPECT_TRUE(Initialises(t, initErr)) << initErr.AsCStr();
    }
    // coast_range has lakes (the table is not trivially empty).
    WorldStructure coast;
    std::string error;
    ASSERT_TRUE(LoadBaked("coast_range", coast, error)) << error;
    HydrologyTerrain t;
    String256 err;
    ASSERT_TRUE(BuildFromWorld(coast, t, err)) << err.AsCStr();
    EXPECT_GT(t.basins.Size(), 0u);
}

// The persisted path on a real world: a generated world is exported (version 3 file with bed and basin table), re-imported
// and ingested. The table has basins, is not lakes-only, the bed matches the world and every basin has a valid spill.
TEST(HydrologyRealWorld, ExportedGeneratedWorldCarriesBasinTableAndBedThroughReimport)
{
    bool found = false;
    for (uint64_t seed = 1; seed <= 12 && !found; ++seed)
    {
        CoW::WorldGeneration::TestSession s;
        Json::Value a(Json::objectValue);
        a["seed"] = static_cast<Json::UInt64>(seed);
        ASSERT_TRUE(s.Set(a)["success"].asBool());
        Dia::Maths::RandomStream rng{ 1 };
        for (int i = 0; i < 400 && (s.IsDirty() || s.IsGenerating() || s.Revision() == 0); ++i) { s.Tick(rng); }

        std::string text;
        Draoi::HexWorld::JsonIssue issue;
        ASSERT_TRUE(Draoi::HexWorld::ExportWorldText(s.World(), CoW::WorldGeneration::Testing::TestImportContext(), text, issue))
            << issue.field << ": " << issue.message;
        WorldStructure w;
        std::string error;
        ASSERT_TRUE(ImportText(text, w, error)) << error;
        ASSERT_FALSE(w.basinsFromLakesOnly);
        ASSERT_EQ(w.bedElevation.size(), static_cast<size_t>(w.CellCount()));

        HydrologyTerrain t;
        String256 err;
        ASSERT_TRUE(BuildFromWorld(w, t, err)) << "seed " << seed << ": " << err.AsCStr();
        EXPECT_FALSE(t.basinsFromLakesOnly);
        EXPECT_TRUE(t.IsConsistent());
        ASSERT_EQ(t.bedElevation.Size(), static_cast<uint32_t>(w.CellCount()));
        for (uint32_t i = 0; i < t.bedElevation.Size(); ++i) { ASSERT_EQ(t.bedElevation[i], w.bedElevation[i]) << i; }
        bool hasDry = false;
        for (uint32_t b = 0; b < t.basins.Size(); ++b) { hasDry = hasDry || !t.basins[b].isLake; }
        if (!hasDry) { continue; }
        found = true;
        EXPECT_GT(t.basins.Size(), 0u);
        const uint32_t cells = static_cast<uint32_t>(t.width * t.height);
        for (uint32_t b = 0; b < t.basins.Size(); ++b)
        {
            const auto& r = t.basins[b];
            ASSERT_GT(r.cellCount, 0u) << b;
            EXPECT_LT(r.spillCell, cells) << b;
            bool inside = false;
            for (uint32_t k = 0; k < r.cellCount; ++k) { inside = inside || t.basinCells[r.firstCell + k] == r.spillCell; }
            EXPECT_FALSE(inside) << "basin " << b << " spills inside itself";
        }
        String256 initErr;
        EXPECT_TRUE(Initialises(t, initErr)) << "seed " << seed << ": " << initErr.AsCStr();
    }
    EXPECT_TRUE(found) << "no seed in 1..12 gave a world with a non-lake basin";
}

// AC 6 stepped half on the shipped worlds through the module: no lakes-only Info, lake cells Deep, a protected lake cell
// Fordable. The baked files carry no protected-cell data (is_protected is a runtime field), so one lake cell is marked.
TEST(HydrologyRealWorld, ShippedWorldSteppedThroughModuleHasDeepLakesAndAFordableProtectedCell)
{
    for (const char* id : kBakedIds)
    {
        SCOPED_TRACE(id);
        WorldStructure w;
        std::string error;
        ASSERT_TRUE(LoadBaked(id, w, error)) << error;
        HydrologyTerrain probe;
        String256 err;
        ASSERT_TRUE(BuildFromWorld(w, probe, err)) << err.AsCStr();
        const std::vector<uint32_t> lakes = LakeCells(probe);
        if (lakes.empty()) { continue; }   // a world with no lakes has nothing to check Deep

        RealRig rig(static_cast<uint32_t>(w.CellCount()));
        rig.source.world = w;
        rig.source.protectedCells.push_back(lakes.front());
        ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
        rig.Announce(9);
        rig.Announce(9);   // idempotent
        ASSERT_TRUE(rig.module.IsReady(9));
        EXPECT_EQ(1u, rig.source.calls);
        EXPECT_EQ(0u, rig.log.Count(Level::kInfo, "lakes only")) << "a version 3 world has its basin table";
        for (uint64_t week = 1; week <= 3; ++week) { rig.Step(7 * week); }

        const auto snap = rig.module.GetSnapshot();
        ASSERT_EQ(static_cast<uint32_t>(w.CellCount()), snap.GetCellCount());
        EXPECT_EQ(Passability::Fordable, snap.PassabilityAt(lakes.front()));
        // With a real bed a lake's shallow shore cells are Fordable by depth; the rest are Deep, and every lake has some.
        size_t deep = 0;
        for (size_t i = 1; i < lakes.size(); ++i)
        {
            const Passability p = snap.PassabilityAt(lakes[i]);
            EXPECT_TRUE(p == Passability::Deep || p == Passability::Fordable) << "lake cell " << lakes[i];
            if (p == Passability::Deep) { ++deep; }
        }
        EXPECT_GT(deep, 0u) << "a lake with no deep cell";
        EXPECT_GT(lakes.size(), 1u);
    }
}

// AC 7 on a real world: a world Initialise-time ingest rejects (a persisted basin that spills inside itself) is not ready,
// logs an Error with the reason, is Failing kInitFailed, starts no job and publishes no WorldGenerationFailed.
TEST(HydrologyRealWorld, RealWorldWithABasinSpillingInsideItselfIsRejectedWithReason)
{
    WorldStructure w;
    std::string error;
    ASSERT_TRUE(LoadBaked("coast_range", w, error)) << error;
    HydrologyTerrain probe;
    String256 err;
    ASSERT_TRUE(BuildFromWorld(w, probe, err)) << err.AsCStr();
    const std::vector<uint32_t> lakes = LakeCells(probe);
    ASSERT_FALSE(lakes.empty());

    // Give the real world bed data and a one-cell basin whose pour point is its own cell.
    w.bedElevation.assign(static_cast<size_t>(w.CellCount()), 0.0f);
    for (int i = 0; i < w.CellCount(); ++i) { w.bedElevation[i] = w.Cells()[i].elevation; }
    Draoi::HexWorld::WorldBasin bad;
    bad.cells = { static_cast<int>(lakes.front()) };
    bad.spillHeight = w.Cells()[lakes.front()].elevation;
    bad.spillCell = static_cast<int>(lakes.front());
    w.basins = { bad };
    w.basinsFromLakesOnly = false;

    RealRig rig(static_cast<uint32_t>(w.CellCount()));
    rig.source.world = w;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(3);

    auto& stage = rig.module.GetStage();
    EXPECT_FALSE(rig.module.IsReady(3));
    EXPECT_EQ(HealthStatus::kFailing, stage.GetHealth().status);
    EXPECT_EQ(kRealCauseInit, stage.GetCauseCode());
    EXPECT_EQ(1u, rig.log.Count(Level::kError, "inside its own basin"));
    EXPECT_FALSE(stage.HasPending());
    EXPECT_FALSE(stage.HasActive());
    EXPECT_FALSE(stage.SpinUpRunning());
    EXPECT_EQ(0u, rig.failedSeen);
}

// AC 8 on a real world: not ready before the announcement, ready for its revision after the spin-up, not for the next.
TEST(HydrologyRealWorld, IsReadyIsTrueForTheRealWorldsRevisionAndFalseForTheNext)
{
    WorldStructure w;
    std::string error;
    ASSERT_TRUE(LoadBaked("dry_interior", w, error)) << error;
    RealRig rig(static_cast<uint32_t>(w.CellCount()));
    rig.source.world = w;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_FALSE(rig.module.IsReady(5));
    EXPECT_EQ(0u, rig.module.GetSnapshot().GetCellCount());

    rig.Announce(5);
    EXPECT_FALSE(rig.module.GetStage().SpinUpRunning());
    EXPECT_TRUE(rig.module.IsReady(5));
    EXPECT_FALSE(rig.module.IsReady(6));
    EXPECT_FALSE(rig.module.IsReady(4));
    EXPECT_EQ(static_cast<uint32_t>(w.CellCount()), rig.module.GetSnapshot().GetCellCount());
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
}
