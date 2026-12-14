// A4 Living Weather row 6: storm genesis through the real WeatherStage (AC 5, 6, 12): live steps start `weather`-source storms,
// spin-up stays calm, two identical stages agree bit for bit, a save taken mid-step and reloaded continues bit-identically with
// no double genesis, and different world seeds give different storms.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md
#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DiaSaveGame/LoadContext.h>
#include <DiaSaveGame/SaveContext.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DraoiHexWorld/WorldStructure.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <World/Weather/WeatherSaveFields.h>
#include <World/Weather/WeatherSaveParticipant.h>
#include <World/Weather/WeatherStage.h>
#include <World/Weather/WeatherTerrainBuilder.h>

#include "WeatherTestWorld.h"

namespace
{
namespace WT = Draoi::HexWorld::Weather::Testing;
using Draoi::HexWorld::Weather::InfluenceInfo;
using Draoi::HexWorld::Weather::WeatherParameters;

const char* kLayersSidecarPath = "Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json";

std::string ReadShippedSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / kLayersSidecarPath;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    ADD_FAILURE() << "sidecar not found: " << kLayersSidecarPath;
    return std::string();
}

bool PublishSidecar(Dia::ValueSchema::ValueSchemaRegistry& reg, const std::string& text)
{
    Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), "fixture.json");
    if (!r.mOk) { return false; }
    for (unsigned i = 0; i < r.mEntries.Size(); ++i)
    {
        if (reg.Register(r.mEntries[i]) != Dia::ValueSchema::RegisterResult::Ok) { return false; }
    }
    reg.Publish();
    return true;
}

class World : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 2;
        o.latitudeRamp = true;
        Draoi::HexWorld::Weather::WeatherTerrain built = WT::MakeHexTerrain(8, 6, o);
        built.worldSeed = seed;
        WeatherTestWorld::CopyTerrain(built, terrain);
        view.present = true;
        view.width = 8;
        view.height = 6;
        return true;
    }
    uint64_t seed = 4242;
};

struct NullHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

class TextSource : public CoW::Weather::IWeatherSidecarSource
{
public:
    explicit TextSource(const std::string& t) : text(t) {}
    bool Read(std::string& out, std::string&) override { out = text; return true; }
    std::string text;
};

const char* kKindsData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"pressure\":-0.3,\"moisture\":0.2}]}";
const char* kKindsSidecar =
    "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
    "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}";

// An 8 x 6 world, two ocean columns: a high rate with the smallest spacing and margin, so almost every live week starts storms.
WeatherParameters GenesisParams()
{
    WeatherParameters p = WT::MakeTestParams();
    p.stormGenesisEnabled = true;
    p.stormRateCalm = 2.0f;
    p.stormRateStormy = 2.0f;
    p.stormPeakDay = 273;
    p.stormMaxActive = 6;
    p.stormMinSpacing = 1;
    p.stormEdgeMargin = 0;
    p.stormMinTemperature = 0.0f;
    p.stormMinMoisture = 0.0f;
    p.stormStrength = 1.0f;
    p.stormRadius = 1;
    p.stormHemisphereMode = Draoi::HexWorld::Weather::StormHemisphereMode::Flat;
    p.stormEquatorLatitude = 0.5f;
    return p;
}

struct Rig
{
    explicit Rig(uint64_t seed = 4242, bool genesis = true) : participant(stage)
    {
        source.seed = seed;
        EXPECT_TRUE(PublishSidecar(layers, ReadShippedSidecar()));
        Draoi::HexWorld::SaveError err;
        EXPECT_TRUE(participant.ConfigureSchema(layers, err)) << err.field.AsCStr();
        stage.SetWorldSource(&source);
        stage.SetRegistry(&WT::TestRegistry());
        WeatherParameters p = GenesisParams();
        p.stormGenesisEnabled = genesis;
        stage.SetParameters(p);
        stage.SetSpinupWeeks(4);
        stage.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
        stage.SetGenerationHold(&hold);
        TextSource data(kKindsData), sidecar(kKindsSidecar);
        EXPECT_TRUE(stage.LoadInfluenceKinds(data, sidecar, "influence_kinds.json"));
        stage.Start();
        stage.NotifySubscribed();
    }
    ~Rig() { stage.Stop(); }

    void Announce(uint32_t revision) { stage.OnWorldComplete(revision); stage.Update(); }
    void Capture(uint32_t week) { stage.Capture(static_cast<Dia::DeferredStep::StepKey>(week * 7)); }
    void Step(uint32_t week) { Capture(week); stage.Run(exec); stage.Commit(); }
    void RunInFlight(uint32_t week) { Capture(week); stage.Run(exec); }

    static Json::Value Reparse(const Json::Value& value)
    {
        const std::string text = Draoi::HexWorld::Serialize(value);
        Json::Value parsed;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, parsed));
        return parsed;
    }
    Json::Value Record()
    {
        Dia::SaveGame::SaveContext ctx;
        participant.Serialize(ctx);
        return Reparse(ctx.Root());
    }
    Json::Value PendingSave()
    {
        Dia::SaveGame::SaveContext ctx;
        ctx.BeginObject(Dia::Core::StringCRC("stage_0"));
        stage.SerializePending(ctx);
        ctx.EndObject();
        return Reparse(ctx.Root());
    }
    bool Load(const Json::Value& record)
    {
        Dia::SaveGame::LoadContext vctx(record);
        if (!participant.Validate(vctx)) { return false; }
        Dia::SaveGame::LoadContext ctx(record);
        participant.Deserialize(ctx);
        return true;
    }
    void LoadPending(const Json::Value& save)
    {
        Dia::SaveGame::LoadContext vctx(save);
        ASSERT_TRUE(vctx.BeginObject(Dia::Core::StringCRC("stage_0")));
        ASSERT_TRUE(stage.ValidatePending(vctx));
        vctx.EndObject();
        Dia::SaveGame::LoadContext ctx(save);
        ASSERT_TRUE(ctx.BeginObject(Dia::Core::StringCRC("stage_0")));
        stage.DeserializePending(ctx);
        ctx.EndObject();
    }

    uint32_t Count() const { return stage.GetInfluenceBook().Count(); }
    uint32_t WeatherCount() const
    {
        Dia::Core::Containers::DynamicArray<InfluenceInfo> list;
        stage.ListInfluences(list);
        uint32_t n = 0;
        for (uint32_t i = 0; i < list.Size(); ++i)
        {
            if (list[i].desc.source.system == Dia::Core::StringCRC("weather")) { ++n; }
        }
        return n;
    }

    World source;
    NullHold hold;
    Dia::ValueSchema::ValueSchemaRegistry layers;
    CoW::Weather::WeatherStage stage;
    CoW::Weather::WeatherSaveParticipant participant;
    Dia::ParallelExecutor::SerialExecutor exec;
};

uint32_t BitsOf(float f) { uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u; }

struct State
{
    std::vector<uint32_t> fields;
    std::vector<uint32_t> book;
    uint32_t nextId = 0;
    bool operator==(const State& o) const { return fields == o.fields && book == o.book && nextId == o.nextId; }
};

State Take(Rig& r)
{
    State s;
    const auto* sim = r.stage.ReadableSim();
    const float* ptrs[CoW::Weather::kWeatherSaveFieldCount];
    CoW::Weather::WeatherFieldPointers(sim->Fields(), ptrs);
    for (uint32_t f = 0; f < CoW::Weather::kWeatherSaveFieldCount; ++f)
    {
        for (uint32_t c = 0; c < sim->Fields().CellCount(); ++c) { s.fields.push_back(BitsOf(ptrs[f][c])); }
    }
    Dia::Core::Containers::DynamicArray<InfluenceInfo> list;
    r.stage.ListInfluences(list);
    for (uint32_t i = 0; i < list.Size(); ++i)
    {
        const InfluenceInfo& e = list[i];
        s.book.push_back(e.id);
        s.book.push_back(static_cast<uint32_t>(std::hash<Dia::Core::StringCRC>()(e.desc.source.system)));
        s.book.push_back(e.desc.region.centre);
        s.book.push_back(e.desc.region.radius);
        s.book.push_back(e.addedDay);
        s.book.push_back(e.weeksApplied);
        s.book.push_back(static_cast<uint32_t>(e.state));
    }
    s.nextId = r.stage.GetInfluenceBook().NextId();
    return s;
}

std::vector<uint32_t> StormCentresOverWeeks(Rig& r, uint32_t first, uint32_t weeks)
{
    std::vector<uint32_t> centres;
    for (uint32_t w = first; w < first + weeks; ++w)
    {
        r.Capture(w);
        Dia::Core::Containers::DynamicArray<InfluenceInfo> list;
        r.stage.ListInfluences(list);
        for (uint32_t i = 0; i < list.Size(); ++i) { centres.push_back(list[i].desc.region.centre); }
        r.stage.Run(r.exec);
        r.stage.Commit();
    }
    return centres;
}
}

TEST(WeatherGenesisStage, SpinUpStartsCalm)
{
    Rig r;
    r.Announce(5);
    ASSERT_TRUE(r.stage.IsReady());
    EXPECT_EQ(0u, r.Count()) << "genesis does not run in the spin-up";
}

TEST(WeatherGenesisStage, LiveStepsStartStormsListedWithSourceWeather)
{
    Rig r;
    r.Announce(5);
    uint32_t seen = 0;
    for (uint32_t w = 1; w <= 6; ++w)
    {
        r.Capture(w);
        seen += r.WeatherCount();
        EXPECT_EQ(r.Count(), r.WeatherCount()) << "every storm in this run is the sim's own";
        r.stage.Run(r.exec);
        r.stage.Commit();
        EXPECT_EQ(0u, r.Count()) << "a genesis storm lasts one week of influence (the carried anomaly does the rest)";
    }
    EXPECT_GT(seen, 0u);
}

TEST(WeatherGenesisStage, DisabledStartsNoStorms)
{
    Rig r(4242, false);
    r.Announce(5);
    for (uint32_t w = 1; w <= 6; ++w) { r.Step(w); EXPECT_EQ(0u, r.Count()); }
}

TEST(WeatherGenesisStage, TwoIdenticalStagesAgreeBitForBit)
{
    Rig a, b;
    a.Announce(5);
    b.Announce(5);
    for (uint32_t w = 1; w <= 14; ++w)
    {
        a.Step(w);
        b.Step(w);
        ASSERT_TRUE(Take(a) == Take(b)) << "week " << w;
    }
}

TEST(WeatherGenesisStage, DifferentWorldSeedsStartDifferentStorms)
{
    Rig a(1001), b(2002);
    a.Announce(5);
    b.Announce(5);
    const std::vector<uint32_t> ca = StormCentresOverWeeks(a, 1, 8);
    const std::vector<uint32_t> cb = StormCentresOverWeeks(b, 1, 8);
    ASSERT_FALSE(ca.empty());
    ASSERT_FALSE(cb.empty());
    EXPECT_NE(ca, cb);
}

TEST(WeatherGenesisStage, AMidStepSaveReloadedContinuesBitIdenticallyWithoutDoubleGenesis)
{
    Rig a;
    a.Announce(5);
    a.Step(1);
    a.Step(2);
    a.RunInFlight(3);   // week 3's genesis storms are latched and in flight
    const uint32_t startedInWeek3 = a.WeatherCount();
    ASSERT_GT(startedInWeek3, 0u);
    const Json::Value record = a.Record();
    const Json::Value pending = a.PendingSave();
    ASSERT_TRUE(pending["stage_0"]["valid"].asBool());
    a.stage.Commit();

    Rig b;
    b.Announce(5);
    ASSERT_TRUE(b.Load(record));
    b.LoadPending(pending);
    ASSERT_TRUE(b.stage.IsReady());
    EXPECT_EQ(startedInWeek3, b.WeatherCount()) << "the reload restores week 3's storms, it does not start them again";
    b.stage.Commit();
    ASSERT_TRUE(Take(a) == Take(b)) << "the apply-time commit matches the uninterrupted run";

    for (uint32_t w = 4; w <= 20; ++w)
    {
        a.Step(w);
        b.Step(w);
        ASSERT_TRUE(Take(a) == Take(b)) << "week " << w;
    }
}

TEST(WeatherGenesisStage, ABuiltTerrainCarriesTheWorldsGenerationSeed)
{
    Draoi::HexWorld::WorldStructure world;
    world.Resize(Draoi::HexWorld::GridDimensions{ 8, 6 });
    world.provenance.seed = 424242u;
    Draoi::HexWorld::Weather::WeatherTerrain terrain;
    ASSERT_TRUE(CoW::Weather::BuildWeatherTerrain(world, terrain));
    EXPECT_EQ(424242u, terrain.worldSeed);
}
