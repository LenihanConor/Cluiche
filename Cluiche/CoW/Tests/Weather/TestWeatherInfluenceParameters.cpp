// A4 weather-influence Task 2d: a kind row's optional `parameters` list ({key, op, value}) becomes DiaAttribute modifiers on
// the weather ParameterFile while an influence of the kind is live. Catalogue-load legality (unknown key, illegal op for the
// parameter's kind) and the stage's apply-at-latch / remove-on-expiry-or-removal lifecycle.
#include <Modules/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include "WeatherParamTestKit.h"

#include <DiaSaveGame/LoadContext.h>
#include <DiaSaveGame/SaveContext.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <Modules/Weather/WeatherSaveParticipant.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>

namespace
{
using namespace WeatherParamKit;
using Dia::Core::StringCRC;
using Draoi::HexWorld::Weather::InfluenceKindCatalogue;
using Draoi::HexWorld::Weather::InfluenceKindError;

std::string ReadShipped(const char* name)
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / (std::string("Cluiche/Assets/CoW/Global/Weather/") + name);
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ADD_FAILURE() << "not found: " << name;
    return std::string();
}

const char* kKey = "solar.cloud_albedo";   // float 0.2..0.6, default 0.4

std::string KindsWith(const std::string& parametersJson)
{
    return "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
           "{\"id\":\"haze\",\"name\":\"Haze\",\"mode\":\"sustained\",\"parameters\":" + parametersJson + "},"
           "{\"id\":\"warmer\",\"name\":\"Warmer\",\"mode\":\"sustained\",\"temperature\":0.1}]}";
}

class KindSource : public CoW::Weather::IWeatherSidecarSource
{
public:
    explicit KindSource(const std::string& t) : text(t) {}
    bool Read(std::string& out, std::string&) override { out = text; return true; }
    std::string text;
};

class WeatherInfluenceParametersTest : public ParamStageTest
{
protected:
    bool LoadKinds(const std::string& parametersJson)
    {
        if (!Load()) { return false; }
        KindSource data(KindsWith(parametersJson)), sidecar(ReadShipped("influence_kinds.schema.json"));
        return stage.LoadInfluenceKinds(data, sidecar, "influence_kinds.json");
    }
    Dia::Attribute::ParameterFile& File() { return *const_cast<CoW::Weather::WeatherParameterStore&>(stage.Parameters()).File(); }
    uint32_t ModifiersOn(const char* key) { return File().Values().GetModifierCountForAttribute(StringCRC(key)); }
    uint32_t TotalModifiers()
    {
        uint32_t n = 0;
        for (unsigned i = 0; i < File().Values().GetAttributeCount(); ++i)
        {
            n += File().Values().GetModifierCountForAttribute(File().Values().GetAttributeNameByIndex(i));
        }
        return n;
    }
    float Albedo() { return Snapshot().cloudAlbedo; }
    void Ready()
    {
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
    }
};

const char* kAddHaze = "[{\"key\":\"solar.cloud_albedo\",\"op\":\"add\",\"value\":0.1}]";
}

TEST_F(WeatherInfluenceParametersTest, LatchAppliesTheModifierAndTheSnapshotReflectsItExpiryRemovesExactlyThatOne)
{
    ASSERT_TRUE(LoadKinds(kAddHaze));
    Ready();
    // Another modifier on the same attribute that the influence must never touch.
    Dia::Attribute::AttributeModifier other;
    other.modifier_name = StringCRC("other");
    other.attribute_name = StringCRC(kKey);
    other.operation = Dia::Attribute::ModifierOperation::Add;
    other.value = 0.02f;
    other.when_condition[0] = '\0';
    const Dia::Attribute::ModifierHandle otherHandle = File().Values().AddModifier(other);
    ASSERT_TRUE(otherHandle.IsValid());
    EXPECT_NEAR(0.42f, Albedo(), 1e-5f);

    const auto added = stage.AddInfluence(WT::MakeCircleDesc("haze", 20, 3, 0.9f, 2));
    ASSERT_TRUE(added.Ok());
    EXPECT_EQ(1u, ModifiersOn(kKey)) << "a pending influence has not taken effect yet";
    EXPECT_NEAR(0.42f, Albedo(), 1e-5f);

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    EXPECT_EQ(2u, ModifiersOn(kKey));
    EXPECT_NEAR(0.52f, Albedo(), 1e-5f) << "the snapshot taken at Capture includes the influence's effect";
    stage.Run(exec);
    stage.Commit();
    EXPECT_EQ(2u, ModifiersOn(kKey)) << "one week applied, lifetime 2";

    Step(7);   // second applied week: the influence expires
    EXPECT_EQ(1u, ModifiersOn(kKey));
    EXPECT_NEAR(0.42f, Albedo(), 1e-5f);
    File().Values().RemoveModifier(otherHandle);
    EXPECT_EQ(0u, TotalModifiers());
}

TEST_F(WeatherInfluenceParametersTest, RemoveInfluenceRemovesItsModifiersAndNoOthers)
{
    ASSERT_TRUE(LoadKinds("[{\"key\":\"solar.cloud_albedo\",\"op\":\"add\",\"value\":0.1},"
                          "{\"key\":\"solar.cloud_albedo\",\"op\":\"multiply\",\"value\":1.0}]"));
    Ready();
    const auto a = stage.AddInfluence(WT::MakeCircleDesc("haze", 20, 3, 0.9f, 10));
    const auto b = stage.AddInfluence(WT::MakeCircleDesc("haze", 21, 3, 0.9f, 10));
    ASSERT_TRUE(a.Ok());
    ASSERT_TRUE(b.Ok());
    Step(0);
    EXPECT_EQ(4u, TotalModifiers());
    EXPECT_NEAR(0.6f, Albedo(), 1e-5f);   // 0.4 + 0.1 + 0.1, clamped at 0.6 max
    EXPECT_TRUE(stage.RemoveInfluence(a.id));
    EXPECT_EQ(2u, TotalModifiers());
    EXPECT_NEAR(0.5f, Albedo(), 1e-5f);
    EXPECT_EQ(1u, stage.RemoveInfluencesBySource(StringCRC("test")));
    EXPECT_EQ(0u, TotalModifiers());
    EXPECT_NEAR(0.4f, Albedo(), 1e-5f);
}

TEST_F(WeatherInfluenceParametersTest, AddedThenRemovedBeforeAnyLatchNeverTouchesTheFile)
{
    ASSERT_TRUE(LoadKinds(kAddHaze));
    Ready();
    const auto a = stage.AddInfluence(WT::MakeCircleDesc("haze", 20, 3, 0.9f, 4));
    ASSERT_TRUE(a.Ok());
    EXPECT_TRUE(stage.RemoveInfluence(a.id));
    Step(0);
    EXPECT_EQ(0u, TotalModifiers());
    EXPECT_NEAR(0.4f, Albedo(), 1e-5f);
}

TEST_F(WeatherInfluenceParametersTest, AFieldOnlyKindUsesNoModifier)
{
    ASSERT_TRUE(LoadKinds(kAddHaze));
    Ready();
    ASSERT_TRUE(stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 4)).Ok());
    Step(0);
    EXPECT_EQ(0u, TotalModifiers());
    EXPECT_NEAR(0.4f, Albedo(), 1e-5f);
}

TEST_F(WeatherInfluenceParametersTest, AddOnABoolParameterIsRejectedAtLoadNamingRecordAndField)
{
    EXPECT_FALSE(LoadKinds("[{\"key\":\"boundary.edge_inflow\",\"op\":\"add\",\"value\":1}]"));
    const std::string& msg = stage.LastInfluenceKindsError();
    EXPECT_NE(std::string::npos, msg.find("influence_kinds.json")) << msg;
    EXPECT_NE(std::string::npos, msg.find("haze")) << msg;
    EXPECT_NE(std::string::npos, msg.find("parameters[0].key")) << msg;
}

TEST_F(WeatherInfluenceParametersTest, UnknownKeyUnknownOpAndBadOverrideAreRejectedAtLoad)
{
    EXPECT_FALSE(LoadKinds("[{\"key\":\"solar.no_such\",\"op\":\"add\",\"value\":1}]"));
    EXPECT_NE(std::string::npos, stage.LastInfluenceKindsError().find("parameters[0].key"));
    KindSource data(KindsWith("[{\"key\":\"solar.cloud_albedo\",\"op\":\"scale\",\"value\":1}]")), sidecar(ReadShipped("influence_kinds.schema.json"));
    EXPECT_FALSE(stage.LoadInfluenceKinds(data, sidecar, "influence_kinds.json"));
    EXPECT_NE(std::string::npos, stage.LastInfluenceKindsError().find("parameters[0].op"));
}

TEST_F(WeatherInfluenceParametersTest, OverrideOnABoolWithAValidValueIsAccepted)
{
    ASSERT_TRUE(LoadKinds("[{\"key\":\"boundary.edge_inflow\",\"op\":\"override\",\"value\":0}]"));
    Ready();
    ASSERT_TRUE(stage.AddInfluence(WT::MakeCircleDesc("haze", 20, 3, 0.9f, 4)).Ok());
    EXPECT_TRUE(Snapshot().edgeInflow);
    Step(0);
    EXPECT_FALSE(Snapshot().edgeInflow);
    EXPECT_EQ(1u, TotalModifiers());
}

TEST(WeatherInfluenceParametersCatalogue, ParametersAreRejectedWhenNoValidatorIsSupplied)
{
    const Json::Value data = ParseJson(KindsWith(kAddHaze));
    const Json::Value sidecar = ParseJson(ReadShipped("influence_kinds.schema.json"));
    InfluenceKindCatalogue cat;
    InfluenceKindError err;
    EXPECT_FALSE(cat.Load(data, sidecar, "k.json", err));
    EXPECT_STREQ("haze", err.record.AsCStr());
    EXPECT_STREQ("parameters", err.field.AsCStr());
}

TEST(WeatherInfluenceParametersCatalogue, TheFiveShippedKindsCarryNoParameters)
{
    const Json::Value data = ParseJson(ReadShipped("influence_kinds.json"));
    const Json::Value sidecar = ParseJson(ReadShipped("influence_kinds.schema.json"));
    InfluenceKindCatalogue cat;
    InfluenceKindError err;
    ASSERT_TRUE(cat.Load(data, sidecar, "influence_kinds.json", err)) << err.Message().AsCStr();
    EXPECT_EQ(5u, cat.Count());
    for (uint32_t i = 0; i < cat.Count(); ++i) { EXPECT_EQ(0u, cat.At(i).parameterCount) << cat.At(i).idText.AsCStr(); }
}

// Task 2d save/restore: a restored live influence gets its kind's modifiers back (the restore re-applies them), an entry that
// expired before the save is not re-applied, and removing the restored influence removes the modifier again.
TEST_F(WeatherInfluenceParametersTest, RestoredLiveInfluencesGetTheirModifiersBackExpiredOnesDoNotAndRemovalRemovesThem)
{
    ASSERT_TRUE(LoadKinds(kAddHaze));
    Ready();
    const auto expiring = stage.AddInfluence(WT::MakeCircleDesc("haze", 20, 3, 0.9f, 1));
    const auto living = stage.AddInfluence(WT::MakeCircleDesc("haze", 21, 3, 0.9f, 6));
    ASSERT_TRUE(expiring.Ok());
    ASSERT_TRUE(living.Ok());
    Step(0);   // both applied: lifetime 1 expires at this commit
    Step(7);
    ASSERT_EQ(1u, stage.GetInfluenceBook().Count());
    ASSERT_EQ(1u, ModifiersOn(kKey));

    Dia::ValueSchema::ValueSchemaRegistry layers;
    {
        std::string text;
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty() && text.empty())
        {
            const std::filesystem::path c = dir / "Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json";
            if (std::filesystem::is_regular_file(c, ec)) { std::ifstream in(c, std::ios::binary); std::stringstream ss; ss << in.rdbuf(); text = ss.str(); }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) { break; }
            dir = parent;
        }
        ASSERT_FALSE(text.empty());
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), "fixture.json");
        ASSERT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i)
        {
            ASSERT_EQ(Dia::ValueSchema::RegisterResult::Ok, layers.Register(r.mEntries[i]));
        }
        layers.Publish();
    }
    CoW::Weather::WeatherSaveParticipant saver(stage);
    Draoi::HexWorld::SaveError serr;
    ASSERT_TRUE(saver.ConfigureSchema(layers, serr)) << serr.field.AsCStr();
    Dia::SaveGame::SaveContext sctx;
    saver.Serialize(sctx);
    const Json::Value record = ParseJson(DumpJson(sctx.Root()));
    ASSERT_EQ(1u, record["influences"]["items"].size());

    // A fresh stage: same kinds, same world, spun up, then the record restored over it.
    CoW::Weather::WeatherStage fresh;
    fresh.SetWorldSource(&world);
    fresh.SetRegistry(&WT::TestRegistry());
    fresh.SetSpinupWeeks(kSpinUpWeeks);
    fresh.SetGenerationHold(&hold);
    fresh.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);
    fresh.Start();
    CountingSource freshSource;
    CoW::Weather::ParamError ferr;
    ASSERT_TRUE(fresh.LoadParameters(freshSource, {}, ferr));
    KindSource data(KindsWith(kAddHaze)), sidecar(ReadShipped("influence_kinds.schema.json"));
    ASSERT_TRUE(fresh.LoadInfluenceKinds(data, sidecar, "influence_kinds.json"));
    fresh.OnWorldComplete(1);
    while (fresh.RunNextJob()) {}
    fresh.Update();
    ASSERT_TRUE(fresh.IsReadyForRevision(1));
    CoW::Weather::WeatherSaveParticipant loader(fresh);
    ASSERT_TRUE(loader.ConfigureSchema(layers, serr)) << serr.field.AsCStr();
    {
        Dia::SaveGame::LoadContext vctx(record);
        ASSERT_TRUE(loader.Validate(vctx));
        Dia::SaveGame::LoadContext lctx(record);
        loader.Deserialize(lctx);
    }
    ASSERT_EQ(1u, fresh.GetInfluenceBook().Count());

    auto freshFile = [&]() -> Dia::Attribute::ParameterFile& { return *const_cast<CoW::Weather::WeatherParameterStore&>(fresh.Parameters()).File(); };
    EXPECT_EQ(1u, freshFile().Values().GetModifierCountForAttribute(StringCRC(kKey))) << "the expired entry is not re-applied";
    fresh.Capture(static_cast<Dia::DeferredStep::StepKey>(14));
    Draoi::HexWorld::Weather::WeatherParameters snap;
    fresh.Parameters().Snapshot(snap);
    EXPECT_NEAR(0.5f, snap.cloudAlbedo, 1e-5f) << "the snapshot taken at the next Capture reflects the restored modifier";
    fresh.Run(exec);
    fresh.Commit();

    Dia::Core::Containers::DynamicArray<Draoi::HexWorld::Weather::InfluenceInfo> list;
    fresh.ListInfluences(list);
    ASSERT_EQ(1u, list.Size());
    EXPECT_TRUE(fresh.RemoveInfluence(list[0].id));
    EXPECT_EQ(0u, freshFile().Values().GetModifierCountForAttribute(StringCRC(kKey)));
    fresh.Stop();
}
