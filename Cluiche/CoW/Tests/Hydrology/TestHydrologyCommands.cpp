// Hydrology debug Feature 5: typed command model and parser (AC 20, parse half).
#include <gtest/gtest.h>
#include <World/Hydrology/Debug/HydrologyCommand.h>
#include <World/Hydrology/Debug/HydrologyCommandSink.h>
#include <World/Hydrology/Debug/HydrologyCommands.h>
#include <World/Hydrology/HydrologyParameterRules.h>
#include <Shared/Debug/Testing/FakeSimCommandHost.h>
#include <DiaCellLayers/Testing/LogCapture.h>
#include "HydrologyStageTestFixture.h"

#include <cstring>
#include <initializer_list>
#include <sstream>
#include <string>

namespace
{
using namespace CoW::Hydrology;

class HydrologyCommandParse : public ::testing::Test
{
protected:
    HydrologyCommandContext MakeContext()
    {
        HydrologyCommandContext ctx;
        ctx.cellCount = 100;
        ctx.gridWidth = 10;
        ctx.checkPreset = [](const char* name) { return std::strcmp(name, "wet_year") == 0; };
        ctx.checkBasin = [](uint32_t id) { return id == 3u; };
        return ctx;
    }

    Json::Value Obj() { return Json::Value(Json::objectValue); }

    HydrologyParseResult Parse(HydrologyVerb v, const Json::Value& a) { return ParseHydrologyCommand(v, a, MakeContext()); }

    void ExpectError(const HydrologyParseResult& r, const char* field)
    {
        EXPECT_FALSE(r.ok);
        EXPECT_STREQ(field, r.error.field.AsCStr());
        EXPECT_FALSE(r.error.message.IsEmpty());
    }
};

TEST_F(HydrologyCommandParse, StateWithoutCell)
{
    auto r = Parse(HydrologyVerb::State, Obj());
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(HydrologyCommandKind::State, r.command.kind);
    EXPECT_FALSE(r.command.hasCell);
}

TEST_F(HydrologyCommandParse, StateWithCellIndex)
{
    Json::Value a = Obj(); a["cell"] = 42;
    auto r = Parse(HydrologyVerb::State, a);
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.command.hasCell);
    EXPECT_EQ(42u, r.command.cell);
}

TEST_F(HydrologyCommandParse, StateWithCellQR)
{
    Json::Value a = Obj(); a["cell"]["q"] = 4; a["cell"]["r"] = 2;
    auto r = Parse(HydrologyVerb::State, a);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(24u, r.command.cell);
}

TEST_F(HydrologyCommandParse, CellOutOfRangeRejected)
{
    Json::Value a = Obj(); a["cell"] = 100;
    ExpectError(Parse(HydrologyVerb::State, a), "cell");
    Json::Value b = Obj(); b["cell"] = -1;
    ExpectError(Parse(HydrologyVerb::State, b), "cell");
    Json::Value c = Obj(); c["cell"]["q"] = 10; c["cell"]["r"] = 0;
    ExpectError(Parse(HydrologyVerb::State, c), "cell");
}

TEST_F(HydrologyCommandParse, UnknownArgumentRejected)
{
    Json::Value a = Obj(); a["bogus"] = 1;
    ExpectError(Parse(HydrologyVerb::State, a), "bogus");
    ExpectError(Parse(HydrologyVerb::Basins, a), "bogus");
    ExpectError(Parse(HydrologyVerb::Balance, a), "bogus");
    Json::Value f = Obj(); f["kind"] = "floods"; f["bogus"] = 1;
    ExpectError(Parse(HydrologyVerb::Find, f), "bogus");
    Json::Value p = Obj(); p["name"] = "wet_year"; p["bogus"] = 1;
    ExpectError(Parse(HydrologyVerb::Preset, p), "bogus");
}

TEST_F(HydrologyCommandParse, ArgsNotObjectRejected)
{
    ExpectError(Parse(HydrologyVerb::State, Json::Value(5)), "args");
}

TEST_F(HydrologyCommandParse, BasinsDefaultsAndPaging)
{
    auto r = Parse(HydrologyVerb::Basins, Obj());
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(HydrologyCommandKind::Basins, r.command.kind);
    EXPECT_FALSE(r.command.hasBasin);
    EXPECT_EQ(0u, r.command.cursor);
    EXPECT_EQ(kDefaultLimit, r.command.limit);

    Json::Value a = Obj(); a["cursor"] = 20; a["limit"] = 10;
    r = Parse(HydrologyVerb::Basins, a);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(20u, r.command.cursor);
    EXPECT_EQ(10u, r.command.limit);
}

TEST_F(HydrologyCommandParse, BasinsKnownIdParses)
{
    Json::Value a = Obj(); a["id"] = 3;
    auto r = Parse(HydrologyVerb::Basins, a);
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.command.hasBasin);
    EXPECT_EQ(3u, r.command.basin);
}

TEST_F(HydrologyCommandParse, BasinsUnknownIdRejected)
{
    Json::Value a = Obj(); a["id"] = 99;
    ExpectError(Parse(HydrologyVerb::Basins, a), "id");
}

TEST_F(HydrologyCommandParse, FindKinds)
{
    const char* names[] = { "floods", "dry_rivers", "records", "deep" };
    const HydrologyFindKind kinds[] = { HydrologyFindKind::Floods, HydrologyFindKind::DryRivers, HydrologyFindKind::Records, HydrologyFindKind::Deep };
    for (int i = 0; i < 4; ++i)
    {
        Json::Value a = Obj(); a["kind"] = names[i];
        auto r = Parse(HydrologyVerb::Find, a);
        ASSERT_TRUE(r.ok) << names[i];
        EXPECT_EQ(HydrologyCommandKind::Find, r.command.kind);
        EXPECT_EQ(kinds[i], r.command.findKind);
        EXPECT_EQ(kDefaultLimit, r.command.limit);
    }
}

TEST_F(HydrologyCommandParse, FindMissingKindRejected)
{
    ExpectError(Parse(HydrologyVerb::Find, Obj()), "kind");
}

TEST_F(HydrologyCommandParse, FindUnknownKindRejected)
{
    Json::Value a = Obj(); a["kind"] = "tornadoes";
    ExpectError(Parse(HydrologyVerb::Find, a), "kind");
}

TEST_F(HydrologyCommandParse, LimitBounds)
{
    for (int bad : { 0, 201, -5 })
    {
        Json::Value a = Obj(); a["kind"] = "floods"; a["limit"] = bad;
        ExpectError(Parse(HydrologyVerb::Find, a), "limit");
        Json::Value b = Obj(); b["limit"] = bad;
        ExpectError(Parse(HydrologyVerb::Basins, b), "limit");
    }
    for (int ok : { 1, 200 })
    {
        Json::Value a = Obj(); a["kind"] = "floods"; a["limit"] = ok;
        auto r = Parse(HydrologyVerb::Find, a);
        ASSERT_TRUE(r.ok);
        EXPECT_EQ(static_cast<uint32_t>(ok), r.command.limit);
    }
}

TEST_F(HydrologyCommandParse, PresetKnownParses)
{
    Json::Value a = Obj(); a["name"] = "wet_year";
    auto r = Parse(HydrologyVerb::Preset, a);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(HydrologyCommandKind::Preset, r.command.kind);
    EXPECT_STREQ("wet_year", r.command.presetName.AsCStr());
    EXPECT_FALSE(r.command.coupled);

    a["mode"] = "coupled";
    r = Parse(HydrologyVerb::Preset, a);
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.command.coupled);
}

TEST_F(HydrologyCommandParse, PresetErrors)
{
    ExpectError(Parse(HydrologyVerb::Preset, Obj()), "name");
    Json::Value a = Obj(); a["name"] = "nope";
    ExpectError(Parse(HydrologyVerb::Preset, a), "name");
    Json::Value b = Obj(); b["name"] = "wet_year"; b["mode"] = "sideways";
    ExpectError(Parse(HydrologyVerb::Preset, b), "mode");
}

TEST_F(HydrologyCommandParse, BalanceWithoutWeeksIsLiveRecord)
{
    auto r = Parse(HydrologyVerb::Balance, Obj());
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(HydrologyCommandKind::Balance, r.command.kind);
    EXPECT_FALSE(r.command.hasWeeks);
}

TEST_F(HydrologyCommandParse, BalanceWeeksBounds)
{
    for (int bad : { 0, 5, -1 })
    {
        Json::Value a = Obj(); a["weeks"] = bad;
        ExpectError(Parse(HydrologyVerb::Balance, a), "weeks");
    }
    for (int ok : { 1, 4 })
    {
        Json::Value a = Obj(); a["weeks"] = ok;
        auto r = Parse(HydrologyVerb::Balance, a);
        ASSERT_TRUE(r.ok);
        EXPECT_TRUE(r.command.hasWeeks);
        EXPECT_EQ(static_cast<uint32_t>(ok), r.command.weeks);
    }
}

TEST_F(HydrologyCommandParse, NonNumericFieldRejected)
{
    Json::Value a = Obj(); a["weeks"] = "two";
    ExpectError(Parse(HydrologyVerb::Balance, a), "weeks");
}

TEST_F(HydrologyCommandParse, FailureProducesNoCommand)
{
    Json::Value a = Obj(); a["weeks"] = 9;
    auto r = Parse(HydrologyVerb::Balance, a);
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.command.hasWeeks);
}

// ---- HydrologyCommandSink (Feature 5 task 7): DirectSink and the ParamSetAdapter direct path (AC 19 direct half, AC 20) ----

class FakePresetLoader : public IHydrologyPresetLoader
{
public:
    bool Apply(const char* name, HydrologySimulation&, std::string& err) override
    {
        ++applyCalls;
        if (std::strcmp(name, "wet_year") != 0) { err = std::string("name: unknown preset ") + name; return false; }
        applied = name;
        return true;
    }
    void ListNames(Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& out) const override
    {
        out.Reserve(out.Size() + 2);
        out.Add(Dia::Core::Containers::String64("wet_year"));
        out.Add(Dia::Core::Containers::String64("dry_year"));
    }
    int applyCalls = 0;
    std::string applied;
};

class HydrologyCommandSinkTest : public ::testing::Test
{
protected:
    typedef Draoi::HexWorld::Hydrology::HydrologyParameters Params;

    HydrologyCommandSinkTest() : keys(T::ShippedBiomeRegistry()), driver(kN)
    {
        const std::string text = Draoi::HexWorld::Hydrology::TestParamsDetail::ReadSidecar();
        Dia::Attribute::ParamError err;
        EXPECT_TRUE(file.Load(text.c_str(), "hydro_parameters", &keys, err)) << err.reason.AsCStr();
        Draoi::HexWorld::Hydrology::BindHydrologyParameters(binding, T::ShippedBiomeRegistry().Count());
        Dia::Attribute::BindingReport report;
        EXPECT_TRUE(binding.Resolve(file.Schema(), report));
        Dia::Core::Containers::String256 serr;
        EXPECT_TRUE(sim.Initialise(MakeLandTerrain(), Defaults(), T::ShippedBiomeRegistry(), serr)) << serr.AsCStr();
        driver.SetConstant(0.5f, 0.8f);
    }

    Params Defaults()
    {
        Params p;
        binding.Snapshot(file.Values(), p);
        return p;
    }

    void StepWeeks(HydrologySimulation& s, const Params& p, uint32_t weeks)
    {
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t w = 0; w < weeks; ++w) { s.Step(p, driver.ForWeek(w), ex); }
    }

    Draoi::HexWorld::Weather::Testing::RegistryMapKeySource keys;
    Dia::Attribute::ParameterFile file;
    Dia::Attribute::ParamBinding<Params> binding;
    HydrologySimulation sim;
    FixedWaterInput driver;
    FakePresetLoader loader;
};

TEST_F(HydrologyCommandSinkTest, SetParameterIsEffectiveOnTheSim)
{
    DirectSink sink(sim, file, binding, &loader);
    ASSERT_NEAR(0.15f, sink.Snapshot().evapEtRate, 1e-6f);
    const SinkResult r = sink.SetParameter("evap.et_rate", Json::Value(0.0));
    ASSERT_TRUE(r.success) << r.message.AsCStr();
    EXPECT_EQ(0.0f, sink.Snapshot().evapEtRate);

    // Same terrain and input: the sim stepped with the sink's snapshot differs from one stepped with the defaults.
    HydrologySimulation reference;
    Dia::Core::Containers::String256 serr;
    const Params defaults = Defaults();
    ASSERT_TRUE(reference.Initialise(MakeLandTerrain(), defaults, T::ShippedBiomeRegistry(), serr));
    StepWeeks(sim, sink.Snapshot(), 4);
    Params original = sink.Snapshot();
    original.evapEtRate = 0.15f;
    StepWeeks(reference, original, 4);
    EXPECT_FALSE(SameArray(sim.Fields().soilMoisture, reference.Fields().soilMoisture));
}

TEST_F(HydrologyCommandSinkTest, AcceptsAndRejectsExactlyWhatParameterFileDoes)
{
    DirectSink sink(sim, file, binding);
    Dia::Attribute::ParameterFile twin;
    Dia::Attribute::ParamError perr;
    ASSERT_TRUE(twin.Load(Draoi::HexWorld::Hydrology::TestParamsDetail::ReadSidecar().c_str(), "hydro_parameters", &keys, perr));

    struct Case { const char* key; Json::Value value; };
    const Case cases[] = {
        { "evap.et_rate", Json::Value(0.3) },          // in range
        { "evap.et_rate", Json::Value(5.0) },          // out of range
        { "no.such.key", Json::Value(1.0) },           // unknown key
        { "evap.et_rate", Json::Value("high") },       // wrong kind
        { "basin.min_cells", Json::Value(2.5) },       // non-whole int
    };
    for (const Case& c : cases)
    {
        Dia::Attribute::ParamError e;
        const bool expected = twin.Set(Dia::Core::StringCRC(c.key), c.value, e);
        const SinkResult r = sink.SetParameter(c.key, c.value);
        EXPECT_EQ(expected, r.success) << c.key;
        if (!expected)
        {
            EXPECT_NE(nullptr, std::strstr(r.message.AsCStr(), e.reason.AsCStr())) << c.key << ": " << r.message.AsCStr();
            EXPECT_NE(nullptr, std::strstr(r.message.AsCStr(), c.key));
        }
    }
    EXPECT_EQ(twin.Hash(), file.Hash());
}

TEST_F(HydrologyCommandSinkTest, RejectedParameterChangesNothing)
{
    DirectSink sink(sim, file, binding, &loader);
    StepWeeks(sim, Defaults(), 2);
    const uint64_t hash = file.Hash();
    const Json::Value before = file.ToJson(Dia::Attribute::JsonShape::Full);
    const Params snap = sink.Snapshot();
    Dia::Core::Containers::DynamicArray<float> soil(sim.Fields().soilMoisture);

    EXPECT_FALSE(sink.SetParameter("no.such.key", Json::Value(1.0)).success);
    EXPECT_FALSE(sink.SetParameter("evap.et_rate", Json::Value(99.0)).success);
    EXPECT_FALSE(sink.SetParameter("evap.et_rate", Json::Value(-1.0)).success);
    EXPECT_FALSE(sink.SetParameter("", Json::Value(1.0)).success);

    EXPECT_EQ(hash, file.Hash());
    EXPECT_EQ(before, file.ToJson(Dia::Attribute::JsonShape::Full));
    const Params after = sink.Snapshot();
    EXPECT_EQ(0, std::memcmp(&snap, &after, sizeof(Params)));
    EXPECT_TRUE(SameArray(soil, sim.Fields().soilMoisture));
}

TEST_F(HydrologyCommandSinkTest, UnknownPresetChangesNothingAndSurfacesTheError)
{
    DirectSink sink(sim, file, binding, &loader);
    StepWeeks(sim, Defaults(), 2);
    const uint64_t hash = file.Hash();
    Dia::Core::Containers::DynamicArray<float> soil(sim.Fields().soilMoisture);
    Dia::Core::Containers::DynamicArray<float> surface(sim.Fields().surfaceWater);

    const SinkResult r = sink.ApplyPreset("nope");
    EXPECT_FALSE(r.success);
    EXPECT_NE(nullptr, std::strstr(r.message.AsCStr(), "unknown preset nope"));
    EXPECT_EQ(hash, file.Hash());
    EXPECT_TRUE(SameArray(soil, sim.Fields().soilMoisture));
    EXPECT_TRUE(SameArray(surface, sim.Fields().surfaceWater));
    EXPECT_TRUE(loader.applied.empty());
}

TEST_F(HydrologyCommandSinkTest, KnownPresetGoesThroughTheLoader)
{
    DirectSink sink(sim, file, binding, &loader);
    EXPECT_TRUE(sink.ApplyPreset("wet_year").success);
    EXPECT_EQ("wet_year", loader.applied);
}

TEST_F(HydrologyCommandSinkTest, PresetWithoutLoaderIsRefused)
{
    DirectSink sink(sim, file, binding);
    EXPECT_FALSE(sink.ApplyPreset("wet_year").success);
    EXPECT_FALSE(sink.ApplyPreset("").success);
    Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64> names;
    sink.ListPresetNames(names);
    EXPECT_EQ(0u, names.Size());
}

TEST_F(HydrologyCommandSinkTest, ListsPresetNamesFromTheLoader)
{
    DirectSink sink(sim, file, binding, &loader);
    Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64> names;
    sink.ListPresetNames(names);
    ASSERT_EQ(2u, names.Size());
    EXPECT_STREQ("wet_year", names[0u].AsCStr());
    EXPECT_STREQ("dry_year", names[1u].AsCStr());
}

// ---- QueuedSink (Feature 5 task 8): posts into the stage queue, applies at the next Capture (AC 19 queued half, 26, 27) ----

class SidecarText : public CoW::Hydrology::IHydrologySidecarSource
{
public:
    bool Read(std::string& text, std::string&) override
    {
        text = replacement.empty() ? Draoi::HexWorld::Hydrology::TestParamsDetail::ReadSidecar() : replacement;
        return true;
    }
    std::string replacement;   // non-empty: what the next Read returns (a hand-edited sidecar)
};

// A loaded, spun-up stage on the shipped sidecar.
struct StageRig
{
    StageRig()
    {
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        stage.SetSidecarSource(&sidecar);
        stage.Start();
        CoW::Hydrology::ParamError err;
        loaded = stage.LoadParameters(err);
        stage.OnWorldComplete(1);
        stage.Update();
    }
    ~StageRig() { stage.Stop(); }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    float Value(const char* key) { return stage.ParameterFile()->Values().GetValue(Dia::Core::StringCRC(key)); }

    FakeWorldSource source;
    FakeHold hold;
    FakeView view;
    SidecarText sidecar;
    HydrologyStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    bool loaded = false;
};

TEST(HydrologyCommandSinkQueued, SetIsQueuedAndEffectiveAtTheNextCapture)
{
    StageRig rig;
    ASSERT_TRUE(rig.loaded);
    QueuedSink sink(rig.stage);
    const float before = rig.Value("evap.et_rate");
    const SinkResult r = sink.SetParameter("evap.et_rate", Json::Value(0.0));
    ASSERT_TRUE(r.success) << r.message.AsCStr();
    EXPECT_NE(nullptr, std::strstr(r.message.AsCStr(), "next Capture"));
    EXPECT_EQ(1u, rig.stage.QueueCount());
    EXPECT_EQ(before, rig.Value("evap.et_rate"));   // not applied yet
    rig.Step(0);
    EXPECT_EQ(0u, rig.stage.QueueCount());
    EXPECT_EQ(0.0f, rig.Value("evap.et_rate"));
    EXPECT_EQ(0.0f, rig.stage.LastLatchedParameters().evapEtRate);
}

TEST(HydrologyCommandSinkQueued, RejectedRequestsQueueNothing)
{
    StageRig rig;
    ASSERT_TRUE(rig.loaded);
    QueuedSink sink(rig.stage);
    EXPECT_FALSE(sink.SetParameter("no.such.key", Json::Value(1.0)).success);
    EXPECT_FALSE(sink.SetParameter("evap.et_rate", Json::Value(99.0)).success);
    EXPECT_FALSE(sink.SetParameter("evap.et_rate", Json::Value("high")).success);
    EXPECT_FALSE(sink.SetParameter("", Json::Value(1.0)).success);
    EXPECT_FALSE(sink.SetParameter("basin.min_cells", Json::Value(5)).success);   // init-only
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

TEST(HydrologyCommandSinkQueued, PresetIsRefusedAndListsComeFromTheLoader)
{
    StageRig rig;
    ASSERT_TRUE(rig.loaded);
    FakePresetLoader loader;
    QueuedSink sink(rig.stage, &loader);
    const SinkResult r = sink.ApplyPreset("wet_year");
    EXPECT_FALSE(r.success);
    EXPECT_EQ(0, loader.applyCalls);
    EXPECT_EQ(0u, rig.stage.QueueCount());
    Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64> names;
    sink.ListPresetNames(names);
    EXPECT_EQ(2u, names.Size());
}

TEST(HydrologyCommandSinkQueued, FullQueueIsAnErrorReplyChangesNothingAndRecoversAfterDrain)
{
    StageRig rig;
    ASSERT_TRUE(rig.loaded);
    QueuedSink sink(rig.stage);
    uint32_t accepted = 0;
    while (accepted < 1000u && sink.SetParameter("freeze.rate", Json::Value(0.25)).success) { ++accepted; }
    ASSERT_EQ(128u, accepted);
    const uint32_t queued = rig.stage.QueueCount();
    const uint64_t hash = rig.stage.ParametersHash();

    const SinkResult full = sink.SetParameter("freeze.rate", Json::Value(0.75));
    EXPECT_FALSE(full.success);
    EXPECT_NE(nullptr, std::strstr(full.message.AsCStr(), "full"));
    EXPECT_EQ(queued, rig.stage.QueueCount());
    EXPECT_EQ(hash, rig.stage.ParametersHash());

    rig.Step(0);
    EXPECT_EQ(0u, rig.stage.QueueCount());
    EXPECT_EQ(0.25f, rig.Value("freeze.rate"));   // the refused 0.75 never landed
    EXPECT_TRUE(sink.SetParameter("freeze.rate", Json::Value(0.5)).success);
    rig.Step(CoW::kDaysPerWeek);
    EXPECT_EQ(0.5f, rig.Value("freeze.rate"));
}

TEST(HydrologyCommandSinkQueued, DirectAndQueuedSinksGiveIdenticalState)
{
    StageRig direct;
    StageRig queued;
    ASSERT_TRUE(direct.loaded);
    ASSERT_TRUE(queued.loaded);

    Dia::Attribute::ParameterFile& file = *direct.stage.ParameterFile();
    Dia::Attribute::ParamBinding<HydrologyParameters> binding;
    Draoi::HexWorld::Hydrology::BindHydrologyParameters(binding, T::ShippedBiomeRegistry().Count());
    Dia::Attribute::BindingReport report;
    ASSERT_TRUE(binding.Resolve(file.Schema(), report));
    HydrologySimulation unusedSim;   // only a preset would touch it, and no loader is attached
    DirectSink directSink(unusedSim, file, binding);
    QueuedSink queuedSink(queued.stage);

    struct Req { const char* key; Json::Value value; };
    const Req requests[] = {
        { "evap.et_rate", Json::Value(0.3) },
        { "evap.et_rate", Json::Value(5.0) },          // out of range
        { "no.such.key", Json::Value(1.0) },           // unknown
        { "freeze.rate", Json::Value(0.2) },
        { "evap.et_rate", Json::Value("high") },       // wrong kind
        { "", Json::Value(1.0) },                      // missing key
        { "freeze.rate", Json::Value(0.4) },
    };
    for (const Req& q : requests)
    {
        const SinkResult d = directSink.SetParameter(q.key, q.value);
        const SinkResult w = queuedSink.SetParameter(q.key, q.value);
        EXPECT_EQ(d.success, w.success) << q.key;
    }
    EXPECT_FALSE(directSink.ApplyPreset("wet_year").success);
    EXPECT_FALSE(queuedSink.ApplyPreset("wet_year").success);

    for (uint32_t week = 0; week < 3; ++week)
    {
        direct.Step(static_cast<uint64_t>(week) * CoW::kDaysPerWeek);
        queued.Step(static_cast<uint64_t>(week) * CoW::kDaysPerWeek);
    }
    EXPECT_EQ(direct.stage.ParameterFile()->Hash(), queued.stage.ParameterFile()->Hash());
    const HydrologySimulation* a = direct.stage.CommittedSim();
    const HydrologySimulation* b = queued.stage.CommittedSim();
    ASSERT_NE(nullptr, a);
    ASSERT_NE(nullptr, b);
    EXPECT_TRUE(SameFields(a->Fields(), b->Fields()));
}

// ---- HydrologyCommands registration (Feature 5 task 23, AC 18) ----

// Records the full help of every registered entry on top of the kit's fake.
struct HelpHost : public CoW::Debug::Testing::FakeSimCommandHost
{
    bool RegisterQuery(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler h) override
    {
        Keep(help);
        return FakeSimCommandHost::RegisterQuery(name, help, h);
    }
    bool RegisterCommand(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo& help, Handler h) override
    {
        Keep(help);
        return FakeSimCommandHost::RegisterCommand(name, help, h);
    }
    void Keep(const Dia::DebugServer::SimHelpInfo& help)
    {
        if (helpCount < 16u)
        {
            descriptions[helpCount] = help.meta.description != nullptr ? help.meta.description : "";
            categories[helpCount] = help.meta.category != nullptr ? help.meta.category : "";
            ++helpCount;
        }
    }
    uint32_t helpCount = 0;
    std::string descriptions[16];
    std::string categories[16];
};

struct CommandRegistrationRig
{
    CommandRegistrationRig() : sink(stage), commands(stage, sink) {}
    Dia::CellLayers::Testing::LogCapture log{ "HYD" };   // registers the thread log buffer the registration logs through
    HydrologyStage stage;
    QueuedSink sink;
    HydrologyCommands commands;
};

static const char* const kExpectedNames[6] = { "cow.hydro.state", "cow.hydro.basins", "cow.hydro.find", "cow.hydro.preset", "cow.hydro.balance", "cow.hydro.params" };

static bool IsRegisteredName(const HelpHost& host, const char* name)
{
    for (uint32_t i = 0; i < host.regCount; ++i)
    {
        if (host.regNames[i] == Dia::Core::StringCRC(name)) { return true; }
    }
    return false;
}

TEST(HydrologyCommandRegistration, RegistersExactlySixNamesWithHelp)
{
    HelpHost host;   // declared first: the rig unregisters from it on destruction
    CommandRegistrationRig rig;
    ASSERT_TRUE(rig.commands.Register(host));
    EXPECT_TRUE(rig.commands.IsRegistered());
    EXPECT_STREQ("", rig.commands.FailedEntryName());
    ASSERT_EQ(6u, host.regCount);
    for (const char* name : kExpectedNames) { EXPECT_TRUE(IsRegisteredName(host, name)) << name; }
    ASSERT_EQ(6u, host.helpCount);
    for (uint32_t i = 0; i < host.helpCount; ++i)
    {
        EXPECT_GE(host.descriptions[i].size(), 1u) << i;
        EXPECT_LE(host.descriptions[i].size(), 256u) << i;
        EXPECT_EQ("hydrology", host.categories[i]) << i;
    }
}

TEST(HydrologyCommandRegistration, KindsAreFiveQueriesAndPresetAndParamsCommands)
{
    HelpHost host;   // declared first: the rig unregisters from it on destruction
    CommandRegistrationRig rig;
    ASSERT_TRUE(rig.commands.Register(host));
    uint32_t commands = 0;
    for (uint32_t i = 0; i < host.regCount; ++i)
    {
        if (host.regKinds[i] == CoW::Debug::EntryKind::kCommand) { ++commands; }
    }
    EXPECT_EQ(2u, commands);   // preset, params
}

TEST(HydrologyCommandRegistration, ForcedFailureOfTheNthRegistrationLeavesNoneAndNamesTheEntry)
{
    for (uint32_t nth = 1; nth <= 6; ++nth)
    {
        HelpHost host;
        CommandRegistrationRig rig;
        host.failOnNth = nth;
        EXPECT_FALSE(rig.commands.Register(host)) << nth;
        EXPECT_FALSE(rig.commands.IsRegistered()) << nth;
        EXPECT_STREQ(kExpectedNames[nth - 1], rig.commands.FailedEntryName()) << nth;
        EXPECT_EQ(host.regCount, host.unregCount) << nth;   // everything that got in was rolled back
    }
}

TEST(HydrologyCommandRegistration, RegisterUnregisterRegisterAgainWorksAndBalances)
{
    HelpHost host;   // declared first: the rig unregisters from it on destruction
    CommandRegistrationRig rig;
    ASSERT_TRUE(rig.commands.Register(host));
    EXPECT_EQ(0u, host.unregCount);
    rig.commands.Unregister();
    EXPECT_FALSE(rig.commands.IsRegistered());
    EXPECT_EQ(6u, host.unregCount);
    EXPECT_EQ(host.regCount, host.unregCount);
    ASSERT_TRUE(rig.commands.Register(host));
    EXPECT_EQ(12u, host.regCount);
    rig.commands.Unregister();
    EXPECT_EQ(host.regCount, host.unregCount);
}

TEST(HydrologyCommandRegistration, FailureThenSuccessClearsTheFailedName)
{
    HelpHost bad;
    HelpHost good;
    CommandRegistrationRig rig;
    bad.failOnNth = 2;
    EXPECT_FALSE(rig.commands.Register(bad));
    EXPECT_STREQ("cow.hydro.basins", rig.commands.FailedEntryName());
    EXPECT_TRUE(rig.commands.Register(good));
    EXPECT_STREQ("", rig.commands.FailedEntryName());
}

TEST(HydrologyCommandRegistration, DestructorUnregistersAll)
{
    HelpHost host;
    {
        CommandRegistrationRig rig;
        ASSERT_TRUE(rig.commands.Register(host));
    }
    EXPECT_EQ(6u, host.regCount);
    EXPECT_EQ(6u, host.unregCount);
}

// ---- HydrologyCommands handlers (Feature 5 task 24, AC 20, 22 to 25) ----

// Keeps the handlers so the registered names can be called, like the Weather suite's CapturingHost.
class CallableHost : public CoW::Debug::ISimCommandHost
{
public:
    bool RegisterQuery(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo&, Handler h) override { return Add(name, h); }
    bool RegisterCommand(const Dia::Core::StringCRC& name, const Dia::DebugServer::SimHelpInfo&, Handler h) override { return Add(name, h); }
    bool Unregister(const Dia::Core::StringCRC& name, CoW::Debug::EntryKind) override
    {
        for (size_t i = 0; i < live.size(); ++i)
        {
            if (live[i].first == name.AsChar()) { live.erase(live.begin() + static_cast<long>(i)); return true; }
        }
        return false;
    }
    Json::Value Call(const char* name, const Json::Value& args)
    {
        for (auto& e : live) { if (e.first == name) { return e.second(args); } }
        ADD_FAILURE() << "not registered: " << name;
        return Json::Value();
    }
    std::vector<std::pair<std::string, Handler>> live;

private:
    bool Add(const Dia::Core::StringCRC& name, Handler h) { live.emplace_back(name.AsChar(), h); return true; }
};

Json::Value JArgs(const char* json)
{
    Json::Value v;
    Json::Reader reader;
    EXPECT_TRUE(reader.parse(json, v)) << json;
    return v;
}

// A loaded stage stepped `weeks` times on the FakeView (water 0.3, temperature 0.6), with the commands registered on `host`.
struct HandlerRig
{
    explicit HandlerRig(CallableHost& host, uint32_t weeks = 3) : sink(rig.stage), commands(rig.stage, sink)
    {
        for (uint32_t w = 0; w < weeks; ++w) { rig.Step(static_cast<uint64_t>(w) * CoW::kDaysPerWeek); }
        commands.SetRecordTracker(&tracker);
        registered = commands.Register(host);
    }
    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    StageRig rig;
    QueuedSink sink;
    HydrologyCommands commands;
    LakeRecordTracker tracker;
    bool registered = false;
};

TEST(HydrologyCommandHandlers, BeforeTheFirstWorldEveryQueryRepliesASimulationError)
{
    CallableHost host;   // declared first: the rig unregisters from it on destruction
    CommandRegistrationRig rig;
    ASSERT_TRUE(rig.commands.Register(host));
    const char* names[4] = { "cow.hydro.state", "cow.hydro.basins", "cow.hydro.find", "cow.hydro.balance" };
    const char* args[4] = { "{}", "{}", "{\"kind\":\"floods\"}", "{\"weeks\":2}" };
    for (int i = 0; i < 4; ++i)
    {
        const Json::Value r = host.Call(names[i], JArgs(args[i]));
        EXPECT_FALSE(r["success"].asBool()) << names[i];
        EXPECT_EQ("simulation", r["field"].asString()) << names[i];
        EXPECT_EQ(0u, rig.stage.QueueCount());
    }
}

TEST(HydrologyCommandHandlers, StateWithoutACellReportsTotalsAndSources)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    ASSERT_TRUE(rig.rig.loaded);
    const Json::Value r = host.Call("cow.hydro.state", JArgs("{}"));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ(kN, r["cellCount"].asUInt());
    EXPECT_EQ(rig.rig.stage.CommittedSim()->CommittedWeek(), r["week"].asUInt64());
    EXPECT_EQ("weather", r["inputSource"].asString());
    EXPECT_EQ("file", r["parameterSource"].asString());
    EXPECT_EQ(rig.rig.stage.CommittedSim()->LargestTreeNodes(), r["largestTreeNodes"].asUInt());
    EXPECT_TRUE(r.isMember("water"));
    EXPECT_TRUE(r.isMember("flows"));
}

TEST(HydrologyCommandHandlers, StateReportsTheFixedSourceWhenNoWeatherViewFeedsIt)
{
    CallableHost host;
    HandlerRig rig(host, 1);
    rig.rig.stage.SetWeatherView(nullptr);
    FixedWaterInput driver(kN);
    driver.SetConstant(0.2f, 0.5f);
    rig.rig.stage.SetFixedInput(&driver);
    rig.rig.Step(static_cast<uint64_t>(1) * CoW::kDaysPerWeek);
    EXPECT_EQ("fixed", host.Call("cow.hydro.state", JArgs("{}"))["inputSource"].asString());
}

TEST(HydrologyCommandHandlers, StateWithACellGivesItsDetailRowsByIndexOrQR)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const Json::Value a = host.Call("cow.hydro.state", JArgs("{\"cell\":23}"));
    ASSERT_TRUE(a["success"].asBool()) << a.toStyledString();
    EXPECT_EQ(23u, a["cell"].asUInt());
    EXPECT_GT(a["rows"].size(), 0u);
    const Json::Value b = host.Call("cow.hydro.state", JArgs("{\"cell\":{\"q\":3,\"r\":2}}"));
    ASSERT_TRUE(b["success"].asBool()) << b.toStyledString();
    EXPECT_EQ(23u, b["cell"].asUInt());   // r * width + q
}

TEST(HydrologyCommandHandlers, BasinsListsPagesAndFollowsTheNextCursor)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const Json::Value all = host.Call("cow.hydro.basins", JArgs("{}"));
    ASSERT_TRUE(all["success"].asBool()) << all.toStyledString();
    const uint32_t count = all["count"].asUInt();
    ASSERT_GE(count, 2u);
    EXPECT_EQ(count, all["basins"].size());

    const Json::Value p1 = host.Call("cow.hydro.basins", JArgs("{\"limit\":1}"));
    ASSERT_TRUE(p1["success"].asBool()) << p1.toStyledString();
    EXPECT_EQ(1u, p1["basins"].size());
    ASSERT_TRUE(p1.isMember("next"));
    const uint32_t from = p1["next"]["from"].asUInt();
    EXPECT_EQ(1u, from);

    // `from`, `next:{from}` and `cursor` all page the same way.
    Json::Value viaFrom = JArgs("{\"limit\":1}"); viaFrom["from"] = from;
    Json::Value viaNext = JArgs("{\"limit\":1}"); viaNext["next"] = p1["next"];
    Json::Value viaCursor = JArgs("{\"limit\":1}"); viaCursor["cursor"] = from;
    const Json::Value p2 = host.Call("cow.hydro.basins", viaFrom);
    ASSERT_TRUE(p2["success"].asBool()) << p2.toStyledString();
    EXPECT_EQ(from, p2["from"].asUInt());
    EXPECT_EQ(all["basins"][from]["id"], p2["basins"][0u]["id"]);
    EXPECT_EQ(p2, host.Call("cow.hydro.basins", viaNext));
    EXPECT_EQ(p2, host.Call("cow.hydro.basins", viaCursor));
}

TEST(HydrologyCommandHandlers, BasinsOneByIdAndUnknownIdNamesTheField)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const Json::Value one = host.Call("cow.hydro.basins", JArgs("{\"id\":0}"));
    ASSERT_TRUE(one["success"].asBool()) << one.toStyledString();
    EXPECT_TRUE(one["basin"].isMember("footprintCells"));
    const Json::Value bad = host.Call("cow.hydro.basins", JArgs("{\"id\":999}"));
    EXPECT_FALSE(bad["success"].asBool());
    EXPECT_EQ("id", bad["field"].asString());
}

TEST(HydrologyCommandHandlers, FindAnswersEveryKindAndLimitTruncationSaysSo)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    for (const char* kind : { "floods", "dry_rivers", "records", "deep" })
    {
        Json::Value a(Json::objectValue);
        a["kind"] = kind;
        const Json::Value r = host.Call("cow.hydro.find", a);
        ASSERT_TRUE(r["success"].asBool()) << kind << " " << r.toStyledString();
        EXPECT_EQ(std::string(kind), r["kind"].asString());
        EXPECT_EQ(50u, r["limit"].asUInt());
    }
    const Json::Value deep = host.Call("cow.hydro.find", JArgs("{\"kind\":\"deep\"}"));
    ASSERT_GT(deep["count"].asUInt(), 1u);
    EXPECT_FALSE(deep.isMember("truncated"));
    const Json::Value cut = host.Call("cow.hydro.find", JArgs("{\"kind\":\"deep\",\"limit\":1}"));
    ASSERT_TRUE(cut["success"].asBool());
    EXPECT_EQ(deep["count"], cut["count"]);
    EXPECT_EQ(1u, cut["deep"].size());
    EXPECT_TRUE(cut["truncated"].asBool());
}

TEST(HydrologyCommandHandlers, FindRecordsWithoutATrackerNamesTheKind)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    rig.commands.SetRecordTracker(nullptr);
    const Json::Value r = host.Call("cow.hydro.find", JArgs("{\"kind\":\"records\"}"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ("kind", r["field"].asString());
}

TEST(HydrologyCommandHandlers, BalanceWithoutWeeksReportsTheLiveRecord)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const Json::Value r = host.Call("cow.hydro.balance", JArgs("{}"));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ("live", r["mode"].asString());
    EXPECT_EQ(rig.rig.stage.CommittedSim()->LastTotals().error, r["error"].asDouble());
    EXPECT_EQ(rig.rig.stage.CommittedSim()->CommittedWeek(), r["week"].asUInt64());
}

TEST(HydrologyCommandHandlers, BalanceWithWeeksRunsOnACopyAndLeavesTheCommittedStateUntouched)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const HydrologySimulation& committed = *rig.rig.stage.CommittedSim();
    for (uint32_t weeks = 1; weeks <= 4; ++weeks)
    {
        const HydrologySimulation before(committed);
        const double errorBefore = committed.LastTotals().error;

        Json::Value a(Json::objectValue);
        a["weeks"] = weeks;
        const Json::Value r = host.Call("cow.hydro.balance", a);
        ASSERT_TRUE(r["success"].asBool()) << weeks << " " << r.toStyledString();
        EXPECT_EQ("run", r["mode"].asString());
        EXPECT_EQ(weeks, r["weeks"].asUInt());
        EXPECT_EQ(weeks, r["weekErrors"].size());

        // Same as the pure run over the last applied week's mean input (water 0.3, temperature 0.6) and the latched parameters.
        HydrologyParameters params;
        rig.rig.stage.ParametersForWeather(params);
        BalanceRunInput in;
        in.waterToGround = 0.3f;
        in.temperature = 0.6f;
        const BalanceRunResult direct = RunBalance(committed, params, weeks, in);
        ASSERT_TRUE(direct.ok);
        EXPECT_EQ(direct.worstError, r["worstError"].asDouble());

        EXPECT_TRUE(SameFields(before.Fields(), committed.Fields())) << weeks;
        EXPECT_EQ(before.CommittedWeek(), committed.CommittedWeek());
        EXPECT_EQ(errorBefore, committed.LastTotals().error);
        EXPECT_EQ(0, std::memcmp(&before.LastTotals(), &committed.LastTotals(), sizeof(Draoi::HexWorld::Hydrology::WaterTotals)));
    }
}

TEST(HydrologyCommandHandlers, BalanceWithWeeksBeforeAnyAppliedWeekNamesTheInput)
{
    CallableHost host;
    HandlerRig rig(host, 0);
    ASSERT_TRUE(rig.registered);
    ASSERT_NE(nullptr, rig.rig.stage.CommittedSim());
    const Json::Value r = host.Call("cow.hydro.balance", JArgs("{\"weeks\":2}"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ("input", r["field"].asString());
}

TEST(HydrologyCommandHandlers, BadArgumentsNameTheFieldQueueNothingAndLogOneWarning)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    struct Case { const char* name; const char* args; const char* field; };
    const Case cases[] = {
        { "cow.hydro.balance", "{\"weeks\":0}", "weeks" },
        { "cow.hydro.balance", "{\"weeks\":5}", "weeks" },
        { "cow.hydro.balance", "{\"weeks\":1.5}", "weeks" },
        { "cow.hydro.balance", "{\"weeks\":\"two\"}", "weeks" },
        { "cow.hydro.state", "{\"cell\":80}", "cell" },
        { "cow.hydro.state", "{\"bogus\":1}", "bogus" },
        { "cow.hydro.basins", "{\"limit\":0}", "limit" },
        { "cow.hydro.find", "{}", "kind" },
        { "cow.hydro.find", "{\"kind\":\"floods\",\"limit\":201}", "limit" },
        { "cow.hydro.find", "{\"kind\":\"tornadoes\"}", "kind" },
    };
    for (const Case& c : cases)
    {
        rig.log.Clear();
        const Json::Value r = host.Call(c.name, JArgs(c.args));
        EXPECT_FALSE(r["success"].asBool()) << c.name << " " << c.args;
        EXPECT_EQ(c.field, r["field"].asString()) << c.name << " " << c.args;
        EXPECT_EQ(0u, r["error"].asString().find(std::string(c.field) + ": ")) << r["error"].asString();
        EXPECT_EQ(1u, rig.log.Warnings(c.field)) << c.name << " " << c.args;
        EXPECT_EQ(0u, rig.rig.stage.QueueCount());
    }
}

// ---- HydrologyCommands params and preset (Feature 5 task 25, AC 19 to 21, 27, 35, 41) ----

// The shipped sidecar text with these `default` values changed (a hand-edited sidecar).
std::string SidecarEdited(std::initializer_list<std::pair<const char*, double>> edits)
{
    Json::Value doc;
    Json::CharReaderBuilder builder;
    std::string errs;
    std::istringstream in(Draoi::HexWorld::Hydrology::TestParamsDetail::ReadSidecar());
    EXPECT_TRUE(Json::parseFromStream(builder, in, &doc, &errs)) << errs;
    for (const auto& edit : edits)
    {
        bool found = false;
        for (Json::Value& e : doc["entries"])
        {
            if (e["key"].asString() == edit.first) { e["default"] = edit.second; found = true; }
        }
        EXPECT_TRUE(found) << edit.first;
    }
    Json::StreamWriterBuilder w;
    w["indentation"] = "";
    return Json::writeString(w, doc);
}

void WireDay(HydrologyCommands& commands)
{
    commands.SetDayProvider([]() { CoW::Debug::ParamDayInfo d; d.effectiveDay = 42; d.deferLag = 3; return d; });
}

TEST(HydrologyCommandParams, SetIsQueuedEffectiveAtTheNextCaptureAndTheReplyNamesTheDays)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    WireDay(rig.commands);
    const float before = rig.rig.Value("evap.et_rate");
    const Json::Value r = host.Call("cow.hydro.params", JArgs("{\"action\":\"set\",\"key\":\"evap.et_rate\",\"value\":0}"));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["queued"].asBool());
    EXPECT_EQ(42u, r["effectiveDay"].asUInt());
    EXPECT_EQ(45u, r["visibleDay"].asUInt());
    EXPECT_EQ(1u, rig.rig.stage.QueueCount());
    EXPECT_EQ(before, rig.rig.Value("evap.et_rate"));   // not applied before the Capture
    rig.rig.Step(3 * CoW::kDaysPerWeek);
    EXPECT_EQ(0u, rig.rig.stage.QueueCount());
    EXPECT_EQ(0.0f, rig.rig.Value("evap.et_rate"));
    EXPECT_EQ(0.0f, rig.rig.stage.LastLatchedParameters().evapEtRate);
}

TEST(HydrologyCommandParams, WithoutADayProviderTheReplyOmitsTheDays)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const Json::Value r = host.Call("cow.hydro.params", JArgs("{\"action\":\"set\",\"key\":\"freeze.rate\",\"value\":0.25}"));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_FALSE(r.isMember("effectiveDay"));
    EXPECT_FALSE(r.isMember("visibleDay"));
}

TEST(HydrologyCommandParams, GetAndListWork)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const Json::Value g = host.Call("cow.hydro.params", JArgs("{\"action\":\"get\",\"key\":\"freeze.rate\"}"));
    ASSERT_TRUE(g["success"].asBool()) << g.toStyledString();
    const Json::Value l = host.Call("cow.hydro.params", JArgs("{\"action\":\"list\",\"prefix\":\"freeze.\"}"));
    ASSERT_TRUE(l["success"].asBool()) << l.toStyledString();
    EXPECT_NE(std::string::npos, l.toStyledString().find("freeze.rate"));
}

TEST(HydrologyCommandParams, AcceptsWhatTheParameterFileAcceptsAndAMapKeyGoesThrough)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const Json::Value r = host.Call("cow.hydro.params",
        JArgs("{\"action\":\"set\",\"key\":\"hydro.biome.soil_capacity.Biome.Grassland\",\"value\":0.75}"));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    rig.rig.Step(3 * CoW::kDaysPerWeek);
    EXPECT_EQ(0.75f, rig.rig.Value("hydro.biome.soil_capacity.Biome.Grassland"));
}

TEST(HydrologyCommandParams, RejectedRequestsNameTheKeyQueueNothingAndLogAWarning)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const char* cases[] = {
        "{\"action\":\"set\",\"key\":\"no.such.key\",\"value\":1}",
        "{\"action\":\"set\",\"key\":\"hydro.biome.soil_capacity.Biome.NoSuchBiome\",\"value\":0.5}",
        "{\"action\":\"set\",\"key\":\"hydro.biome.no_such_column.Biome.Grassland\",\"value\":0.5}",
        "{\"action\":\"set\",\"key\":\"evap.et_rate\",\"value\":99}",
        "{\"action\":\"set\",\"key\":\"evap.et_rate\",\"value\":\"high\"}",
    };
    const char* keys[] = { "no.such.key", "NoSuchBiome", "no_such_column", "evap.et_rate", "evap.et_rate" };
    for (size_t i = 0; i < 5; ++i)
    {
        rig.log.Clear();
        const Json::Value r = host.Call("cow.hydro.params", JArgs(cases[i]));
        EXPECT_FALSE(r["success"].asBool()) << cases[i];
        EXPECT_NE(std::string::npos, r["error"].asString().find(keys[i])) << r["error"].asString();
        EXPECT_EQ(1u, rig.log.Warnings(keys[i])) << cases[i];
        EXPECT_EQ(0u, rig.rig.stage.QueueCount()) << cases[i];
    }
}

TEST(HydrologyCommandParams, EveryInitOnlyKeyIsRefusedNamingTheKeyWithOneWarningAndNothingQueued)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const char* keys[] = { "basin.depth_scale", "basin.min_cells", "basin.min_capacity", "init.soil_fraction", "spinup.lake_seed_cold" };
    for (const char* key : keys)
    {
        rig.log.Clear();
        Json::Value args(Json::objectValue);
        args["action"] = "set";
        args["key"] = key;
        args["value"] = 1;
        const Json::Value r = host.Call("cow.hydro.params", args);
        EXPECT_FALSE(r["success"].asBool()) << key;
        EXPECT_EQ("key", r["field"].asString()) << key;
        EXPECT_NE(std::string::npos, r["error"].asString().find(key)) << r["error"].asString();
        EXPECT_NE(std::string::npos, r["error"].asString().find("init-only")) << r["error"].asString();
        EXPECT_EQ(1u, rig.log.Warnings(key)) << key;
        EXPECT_EQ(0u, rig.rig.stage.QueueCount()) << key;
    }
}

TEST(HydrologyCommandParams, AFullQueueIsAnErrorReplyAndNothingIsPartiallyQueued)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const Json::Value req = JArgs("{\"action\":\"set\",\"key\":\"freeze.rate\",\"value\":0.25}");
    uint32_t accepted = 0;
    while (accepted < 1000u && host.Call("cow.hydro.params", req)["success"].asBool()) { ++accepted; }
    ASSERT_EQ(128u, accepted);
    const uint64_t hash = rig.rig.stage.ParametersHash();
    const Json::Value full = host.Call("cow.hydro.params", JArgs("{\"action\":\"set\",\"key\":\"freeze.rate\",\"value\":0.75}"));
    EXPECT_FALSE(full["success"].asBool());
    EXPECT_NE(std::string::npos, full["error"].asString().find("full"));
    EXPECT_EQ(128u, rig.rig.stage.QueueCount());
    EXPECT_EQ(hash, rig.rig.stage.ParametersHash());
    const Json::Value reload = host.Call("cow.hydro.params", JArgs("{\"action\":\"reload\"}"));
    EXPECT_FALSE(reload["success"].asBool());
    EXPECT_EQ(128u, rig.rig.stage.QueueCount());
    rig.rig.Step(3 * CoW::kDaysPerWeek);
    EXPECT_EQ(0.25f, rig.rig.Value("freeze.rate"));   // the refused 0.75 never landed
}

TEST(HydrologyCommandParams, ReloadAppliesLiveKeysAtTheNextStepAndNamesTheDeferredInitOnlyKeysWithOneWarning)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    WireDay(rig.commands);
    const float initBefore = rig.rig.stage.LastInitialiseParameters().initSoilFraction;
    rig.rig.sidecar.replacement = SidecarEdited({ { "freeze.rate", 0.6 }, { "init.soil_fraction", 0.8 } });
    rig.log.Clear();
    const Json::Value r = host.Call("cow.hydro.params", JArgs("{\"action\":\"reload\"}"));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["queued"].asBool());
    EXPECT_EQ(42u, r["effectiveDay"].asUInt());
    EXPECT_EQ(45u, r["visibleDay"].asUInt());
    ASSERT_TRUE(r["deferred"].isArray()) << r.toStyledString();
    ASSERT_EQ(1u, r["deferred"].size()) << r.toStyledString();
    EXPECT_EQ("init.soil_fraction", r["deferred"][0u].asString());
    EXPECT_EQ(0u, rig.log.Warnings("init-only"));   // nothing is logged before the Capture applies it
    EXPECT_EQ(1u, rig.rig.stage.QueueCount());

    rig.rig.Step(3 * CoW::kDaysPerWeek);
    EXPECT_EQ(0.6f, rig.rig.stage.LastLatchedParameters().freezeRate);                        // live: this step
    EXPECT_EQ(0.8f, rig.rig.Value("init.soil_fraction"));                                    // init-only: stored
    EXPECT_EQ(initBefore, rig.rig.stage.LastInitialiseParameters().initSoilFraction);        // the running sim keeps its own
    EXPECT_EQ(1u, rig.log.Warnings("init-only"));
    EXPECT_EQ(1u, rig.log.Warnings("init.soil_fraction"));
}

TEST(HydrologyCommandParams, ReloadWithNoInitOnlyChangeNamesNoDeferredKeysAndABadSidecarQueuesNothing)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    rig.rig.sidecar.replacement = SidecarEdited({ { "freeze.rate", 0.6 } });
    const Json::Value r = host.Call("cow.hydro.params", JArgs("{\"action\":\"reload\"}"));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ(0u, r["deferred"].size());
    EXPECT_EQ(1u, rig.rig.stage.QueueCount());
    rig.rig.Step(3 * CoW::kDaysPerWeek);

    rig.rig.sidecar.replacement = "{ not json";
    const Json::Value bad = host.Call("cow.hydro.params", JArgs("{\"action\":\"reload\"}"));
    EXPECT_FALSE(bad["success"].asBool());
    EXPECT_EQ(0u, rig.rig.stage.QueueCount());
}

TEST(HydrologyCommandParams, SaveDefaultsIsReachableWithTheSidecarIO)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const Json::Value unwired = host.Call("cow.hydro.params", JArgs("{\"action\":\"save_defaults\"}"));
    EXPECT_FALSE(unwired["success"].asBool());   // no sidecar IO yet: a clear error, not a crash

    std::string written;
    rig.commands.SetSidecarIO(
        [](std::string& text, std::string& path)
        {
            text = Draoi::HexWorld::Hydrology::TestParamsDetail::ReadSidecar();
            path = "hydro_parameters.schema.json";
            return true;
        },
        [&written](const std::string& text) { written = text; return true; });
    // A changed live value is what save_defaults writes back as the sidecar default.
    ASSERT_TRUE(host.Call("cow.hydro.params", JArgs("{\"action\":\"set\",\"key\":\"freeze.rate\",\"value\":0.3}"))["success"].asBool());
    rig.rig.Step(3 * CoW::kDaysPerWeek);
    const Json::Value r = host.Call("cow.hydro.params", JArgs("{\"action\":\"save_defaults\"}"));
    EXPECT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_FALSE(written.empty());
}

// A stage, a direct sink over a fake loader and the commands: the preset path with the (unbuilt) presets feature faked.
class HydrologyCommandPresetTest : public HydrologyCommandSinkTest
{
protected:
    HydrologyCommandPresetTest() : sink(sim, file, binding, &loader), commands(stageRig.stage, sink) {}

    CallableHost host;   // declared before the commands: it outlives their unregister
    StageRig stageRig;
    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    DirectSink sink;
    HydrologyCommands commands;
};

TEST_F(HydrologyCommandPresetTest, AKnownPresetGoesThroughTheSinkAndTheReplySaysSo)
{
    ASSERT_TRUE(commands.Register(host));
    const Json::Value r = host.Call("cow.hydro.preset", JArgs("{\"name\":\"wet_year\"}"));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ("wet_year", loader.applied);
    EXPECT_EQ(1, loader.applyCalls);
}

TEST_F(HydrologyCommandPresetTest, AnUnknownPresetNamesTheFieldAndListsTheAvailableNames)
{
    ASSERT_TRUE(commands.Register(host));
    log.Clear();
    const Json::Value r = host.Call("cow.hydro.preset", JArgs("{\"name\":\"monsoon\"}"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_EQ("name", r["field"].asString());
    EXPECT_EQ(0u, r["error"].asString().find("name: ")) << r["error"].asString();
    EXPECT_NE(std::string::npos, r["error"].asString().find("wet_year")) << r["error"].asString();
    EXPECT_NE(std::string::npos, r["error"].asString().find("dry_year")) << r["error"].asString();
    ASSERT_TRUE(r["available"].isArray());
    EXPECT_EQ(2u, r["available"].size());
    EXPECT_EQ(0, loader.applyCalls);   // nothing changed
    EXPECT_EQ(1u, log.Warnings("name"));
}

TEST_F(HydrologyCommandPresetTest, BadArgumentsNameTheFieldAndApplyNothing)
{
    ASSERT_TRUE(commands.Register(host));
    const char* cases[] = { "{}", "{\"name\":3}", "{\"name\":\"wet_year\",\"mode\":\"sideways\"}", "{\"name\":\"wet_year\",\"bogus\":1}" };
    const char* fields[] = { "name", "name", "mode", "bogus" };
    for (size_t i = 0; i < 4; ++i)
    {
        const Json::Value r = host.Call("cow.hydro.preset", JArgs(cases[i]));
        EXPECT_FALSE(r["success"].asBool()) << cases[i];
        EXPECT_EQ(fields[i], r["field"].asString()) << cases[i];
    }
    EXPECT_EQ(0, loader.applyCalls);
}

TEST(HydrologyCommandPreset, TheQueuedSinkRefusesAKnownPresetAndListsTheNamesForAnUnknownOne)
{
    CallableHost host;
    StageRig rig;
    ASSERT_TRUE(rig.loaded);
    FakePresetLoader loader;
    QueuedSink sink(rig.stage, &loader);
    HydrologyCommands commands(rig.stage, sink);
    ASSERT_TRUE(commands.Register(host));
    const Json::Value known = host.Call("cow.hydro.preset", JArgs("{\"name\":\"wet_year\"}"));
    EXPECT_FALSE(known["success"].asBool());
    EXPECT_NE(std::string::npos, known["error"].asString().find("queued sink")) << known["error"].asString();
    const Json::Value unknown = host.Call("cow.hydro.preset", JArgs("{\"name\":\"monsoon\"}"));
    EXPECT_FALSE(unknown["success"].asBool());
    EXPECT_NE(std::string::npos, unknown["error"].asString().find("dry_year")) << unknown["error"].asString();
    EXPECT_EQ(0, loader.applyCalls);
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

TEST(HydrologyCommandPreset, WithoutALoaderTheQueuedSinkRefusalIsTheReply)
{
    CallableHost host;
    StageRig rig;
    ASSERT_TRUE(rig.loaded);
    QueuedSink sink(rig.stage);
    HydrologyCommands commands(rig.stage, sink);
    ASSERT_TRUE(commands.Register(host));
    const Json::Value r = host.Call("cow.hydro.preset", JArgs("{\"name\":\"wet_year\"}"));
    EXPECT_FALSE(r["success"].asBool());
    EXPECT_NE(std::string::npos, r["error"].asString().find("queued sink")) << r["error"].asString();
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

// ---- Task 32 edge tests (exhaustive pass): suite prefix HydrologyCommandEdges ----

// AC 35 in full: every exact init-only key and every init-only prefix the rules list is refused, read from the rules (not copied).
TEST(HydrologyCommandEdges, EveryInitOnlyKeyAndPrefixFromTheRulesIsRefusedNamingTheKeyAndQueuingNothing)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);

    std::vector<std::string> keys;
    uint32_t exactCount = 0, prefixCount = 0;
    const char* const* exact = CoW::Hydrology::ParameterRules::InitOnlyKeys(exactCount);
    const char* const* prefixes = CoW::Hydrology::ParameterRules::InitOnlyPrefixes(prefixCount);
    ASSERT_GT(exactCount, 0u);
    for (uint32_t i = 0; i < exactCount; ++i) { keys.push_back(exact[i]); }
    for (uint32_t i = 0; i < prefixCount; ++i) { keys.push_back(std::string(prefixes[i]) + "anything"); }
    for (const std::string& key : keys) { ASSERT_TRUE(CoW::Hydrology::ParameterRules::IsInitOnlyKey(key.c_str())) << key; }

    for (const std::string& key : keys)
    {
        rig.log.Clear();
        Json::Value args(Json::objectValue);
        args["action"] = "set";
        args["key"] = key;
        args["value"] = 1;
        const Json::Value r = host.Call("cow.hydro.params", args);
        EXPECT_FALSE(r["success"].asBool()) << key;
        EXPECT_EQ("key", r["field"].asString()) << key;
        EXPECT_NE(std::string::npos, r["error"].asString().find(key)) << r["error"].asString();
        EXPECT_NE(std::string::npos, r["error"].asString().find("init-only")) << r["error"].asString();
        EXPECT_EQ(1u, rig.log.Warnings(key.c_str())) << key;
        EXPECT_EQ(0u, rig.rig.stage.QueueCount()) << key;
    }
}

// AC 20/21: a biome table key for a biome id that does not exist, for a column that does (and the reverse), changes nothing.
TEST(HydrologyCommandEdges, ParamsSetForAnUnknownBiomeIdNamesItQueuesNothingAndKeepsEveryOtherBiomeUntouched)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    const float before = rig.rig.Value("hydro.biome.soil_capacity.Biome.Grassland");
    for (const char* bad : { "hydro.biome.soil_capacity.Biome.Atlantis", "hydro.biome.soil_capacity.Atlantis",
                             "hydro.biome.soil_capacity.", "hydro.biome.soil_capacity" })
    {
        rig.log.Clear();
        Json::Value args(Json::objectValue);
        args["action"] = "set";
        args["key"] = bad;
        args["value"] = 0.5;
        const Json::Value r = host.Call("cow.hydro.params", args);
        EXPECT_FALSE(r["success"].asBool()) << bad << " " << r.toStyledString();
        EXPECT_NE(std::string::npos, r["error"].asString().find(bad)) << r["error"].asString();
        EXPECT_EQ(0u, rig.rig.stage.QueueCount()) << bad;
    }
    rig.rig.Step(3 * CoW::kDaysPerWeek);
    EXPECT_EQ(before, rig.rig.Value("hydro.biome.soil_capacity.Biome.Grassland"));
}

// "Commands before the first world is ready": the four queries are covered by the handlers suite; params and preset are here.
TEST(HydrologyCommandEdges, ParamsAndPresetBeforeTheFirstWorldAreErrorRepliesAndQueueNothing)
{
    CallableHost host;   // declared first: the rig unregisters from it on destruction
    CommandRegistrationRig rig;
    ASSERT_TRUE(rig.commands.Register(host));
    ASSERT_EQ(nullptr, rig.stage.CommittedSim());

    const char* paramCalls[] = {
        "{\"action\":\"set\",\"key\":\"freeze.rate\",\"value\":0.25}",
        "{\"action\":\"get\",\"key\":\"freeze.rate\"}",
        "{\"action\":\"reload\"}",
        "{\"action\":\"save_defaults\"}",
    };
    for (const char* call : paramCalls)
    {
        const Json::Value r = host.Call("cow.hydro.params", JArgs(call));
        EXPECT_FALSE(r["success"].asBool()) << call << " " << r.toStyledString();
        EXPECT_EQ(0u, rig.stage.QueueCount()) << call;
    }
    const Json::Value preset = host.Call("cow.hydro.preset", JArgs("{\"name\":\"wet_year\"}"));
    EXPECT_FALSE(preset["success"].asBool()) << preset.toStyledString();
    EXPECT_EQ(0u, rig.stage.QueueCount());
}

// AC 18: the last of the six failing, after five succeeded, leaves none behind.
TEST(HydrologyCommandEdges, TheSixthRegistrationFailingAfterFiveSucceededRollsAllFiveBack)
{
    HelpHost host;
    CommandRegistrationRig rig;
    host.failOnNth = 6;
    EXPECT_FALSE(rig.commands.Register(host));
    EXPECT_FALSE(rig.commands.IsRegistered());
    EXPECT_EQ(5u, host.regCount);     // five went in
    EXPECT_EQ(5u, host.unregCount);   // and all five came out
    EXPECT_STREQ("cow.hydro.params", rig.commands.FailedEntryName());
    for (uint32_t i = 0; i < host.unregCount; ++i)
    {
        bool matched = false;
        for (uint32_t j = 0; j < host.regCount; ++j) { matched = matched || host.unregNames[i] == host.regNames[j]; }
        EXPECT_TRUE(matched) << i;
    }
}

// AC 20: the inclusive bounds at the handler level (the parser level is in HydrologyCommandParse.LimitBounds).
TEST(HydrologyCommandEdges, LimitOneAndTwoHundredAndBasinIdZeroAndOnePastTheLastAtTheHandlers)
{
    CallableHost host;
    HandlerRig rig(host);
    ASSERT_TRUE(rig.registered);
    for (const char* limit : { "1", "200" })
    {
        const std::string find = std::string("{\"kind\":\"floods\",\"limit\":") + limit + "}";
        const Json::Value f = host.Call("cow.hydro.find", JArgs(find.c_str()));
        EXPECT_TRUE(f["success"].asBool()) << find << " " << f.toStyledString();
        const std::string basins = std::string("{\"limit\":") + limit + "}";
        const Json::Value b = host.Call("cow.hydro.basins", JArgs(basins.c_str()));
        EXPECT_TRUE(b["success"].asBool()) << basins << " " << b.toStyledString();
    }
    const uint32_t count = rig.rig.stage.CommittedSim()->WorkingBasins().Size();
    ASSERT_GE(count, 1u);
    EXPECT_TRUE(host.Call("cow.hydro.basins", JArgs("{\"id\":0}"))["success"].asBool());
    Json::Value last(Json::objectValue);
    last["id"] = count - 1;
    EXPECT_TRUE(host.Call("cow.hydro.basins", last)["success"].asBool());
    Json::Value past(Json::objectValue);
    past["id"] = count;
    const Json::Value bad = host.Call("cow.hydro.basins", past);
    EXPECT_FALSE(bad["success"].asBool());
    EXPECT_EQ("id", bad["field"].asString());
    EXPECT_EQ(0u, rig.rig.stage.QueueCount());
}

}  // namespace
