// Hydrology debug Feature 5: typed command model and parser (AC 20, parse half).
#include <gtest/gtest.h>
#include <World/Hydrology/Debug/HydrologyCommand.h>
#include <World/Hydrology/Debug/HydrologyCommandSink.h>
#include "HydrologyStageTestFixture.h"

#include <cstring>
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
        text = Draoi::HexWorld::Hydrology::TestParamsDetail::ReadSidecar();
        return true;
    }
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

}  // namespace
