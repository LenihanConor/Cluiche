// Spec: docs/specs/features/draoi/extract-hexworld-view.md (AC 3, 3c, 12)
#include <gtest/gtest.h>

#include <DraoiHexWorldView/HexWorldViewConfig.h>
#include <DraoiHexWorld/Testing/FakeHexWorldFieldOffer.h>

#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

using namespace Draoi::HexWorld;

namespace
{
    // A sim offering whatever the test names; owner display names come from HexWorldOfferSource.
    class TestOffer : public IHexWorldFieldOffer
    {
    public:
        struct Def { const char* id; const char* group; };
        explicit TestOffer(std::vector<Def> defs) : mDefs(std::move(defs)) {}
        GridDimensions Dimensions() const override { return { 4, 3 }; }
        uint64_t       Revision() const override { return 1; }
        Availability   GetAvailability() const override { return { true, "" }; }
        uint32_t       OfferCount() const override { return static_cast<uint32_t>(mDefs.size()); }
        FieldOffer     OfferAt(uint32_t i) const override
        {
            return { mDefs[i].id, mDefs[i].group, FieldKind::Continuous, 0, &Read, &Version, nullptr };
        }
    private:
        static void     Read(void*, float* out, uint32_t n) { for (uint32_t i = 0; i < n; ++i) { out[i] = 0.0f; } }
        static uint64_t Version(void*) { return 1; }
        std::vector<Def> mDefs;
    };

    Json::Value Parse(const char* text)
    {
        Json::Value v;
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream in(text);
        EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
        return v;
    }

    struct SchemaFixture
    {
        Dia::ValueSchema::ValueSchemaRegistry registry;
        std::unique_ptr<Dia::ValueSchema::ValueSchemaService> service;

        bool Add(const std::string& text, const char* name)
        {
            Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), name);
            if (!r.mOk) { ADD_FAILURE() << r.mFailure.mReason.AsCStr(); return false; }
            for (uint32_t i = 0; i < r.mEntries.Size(); ++i) { registry.Register(r.mEntries[i]); }
            return true;
        }
        void Publish()
        {
            registry.Publish();
            service = std::make_unique<Dia::ValueSchema::ValueSchemaService>(registry);
        }
    };

    const char* kLayersSidecar = R"({
      "format": "dia.value_schema", "version": 1, "for": "test.layers",
      "entries": [
        { "key": "moisture", "kind": "field", "label": "Moisture", "description": "d", "type": "float", "min": 0, "max": 1,
          "ui": { "ramp": "sequential.blue", "hotkey": "m" } },
        { "key": "pressure", "kind": "field", "label": "Pressure", "description": "d", "type": "float", "min": 0, "max": 1 },
        { "key": "weather.storm", "kind": "event", "type": "string", "label": "Storm", "description": "A storm.",
          "payload": [ { "name": "id", "type": "int", "description": "id" } ] }
      ]
    })";

    const char* kTweakSidecarInline = R"({
      "format": "dia.value_schema", "version": 1, "for": "test.view",
      "entries": [
        { "key": "transition_ms", "kind": "parameter", "label": "t", "description": "d", "type": "float", "min": 0, "max": 2000, "default": 100 },
        { "key": "shade_strength", "kind": "parameter", "label": "s", "description": "d", "type": "float", "min": 0, "max": 1, "default": 0.5 }
      ]
    })";

    std::vector<HexWorldOfferSource> OneSource(const IHexWorldFieldOffer& o, const char* owner = "World Generation")
    {
        return { { &o, owner } };
    }

    HexWorldViewConfigResult Load(const char* json, const std::vector<HexWorldOfferSource>& src,
                                  const Dia::ValueSchema::ValueSchemaService* schema = nullptr)
    {
        return HexWorldViewConfig::LoadFromJson(Parse(json), "view.json", src.data(), static_cast<uint32_t>(src.size()),
                                                schema, HexWorldViewConfig::DefaultReservedKeys());
    }
}

TEST(HexWorldViewConfig, UnknownIdIsErrorNamingFileAndIdAndRestBuilds)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"fields":[{"id":"fake.height"},{"id":"nope.missing"},{"id":"fake.biome"}]})", OneSource(sim));
    EXPECT_TRUE(r.loaded);
    ASSERT_EQ(r.layers.size(), 2u);
    EXPECT_EQ(r.layers[0].id, "fake.height");
    EXPECT_EQ(r.layers[1].id, "fake.biome");
    ASSERT_EQ(r.Count(ViewConfigIssue::UnknownOfferId), 1u);
    for (const auto& d : r.diagnostics)
    {
        if (d.issue != ViewConfigIssue::UnknownOfferId) { continue; }
        EXPECT_TRUE(d.isError);
        EXPECT_NE(d.message.find("view.json"), std::string::npos);
        EXPECT_NE(d.message.find("nope.missing"), std::string::npos);
    }
}

TEST(HexWorldViewConfig, OfferedButUnlistedFieldIsNotRegistered)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"fields":[{"id":"fake.height"}]})", OneSource(sim));
    ASSERT_EQ(r.layers.size(), 1u);
    EXPECT_NE(r.FindLayer("fake.height"), nullptr);
    EXPECT_EQ(r.FindLayer("fake.biome"), nullptr);
    EXPECT_EQ(r.ErrorCount(), 0u);
}

TEST(HexWorldViewConfig, ListOrderIsPickerOrderAndGroupFallsBackToOffer)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"fields":[{"id":"fake.biome"},{"id":"fake.height","group":"Custom"}]})", OneSource(sim));
    ASSERT_EQ(r.layers.size(), 2u);
    EXPECT_EQ(r.layers[0].id, "fake.biome");
    EXPECT_EQ(r.layers[0].group, "Ecology");
    EXPECT_EQ(r.layers[1].group, "Custom");
}

TEST(HexWorldViewConfig, DuplicateHotkeyFirstWinsLoggedOnce)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"fields":[{"id":"fake.height","hotkey":"H"},{"id":"fake.biome","hotkey":"h"}]})", OneSource(sim));
    ASSERT_EQ(r.layers.size(), 2u);
    EXPECT_EQ(r.layers[0].hotkey, "h");
    EXPECT_EQ(r.layers[1].hotkey, "");
    EXPECT_EQ(r.Count(ViewConfigIssue::DuplicateHotkey), 1u);
}

TEST(HexWorldViewConfig, ReservedCameraKeyRefusedAndLayerStays)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"fields":[{"id":"fake.height","hotkey":"W"},{"id":"fake.biome","hotkey":"Home"}]})", OneSource(sim));
    ASSERT_EQ(r.layers.size(), 2u);
    EXPECT_EQ(r.layers[0].hotkey, "");
    EXPECT_EQ(r.layers[1].hotkey, "");
    EXPECT_EQ(r.Count(ViewConfigIssue::ReservedHotkey), 2u);
    EXPECT_EQ(r.Count(ViewConfigIssue::DuplicateHotkey), 0u);
}

TEST(HexWorldViewConfig, LayersWithoutHotkeyGetNone)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"fields":[{"id":"fake.height"},{"id":"fake.biome"}]})", OneSource(sim));
    for (const auto& l : r.layers) { EXPECT_TRUE(l.hotkey.empty()) << l.id; }
    EXPECT_EQ(r.diagnostics.size(), 0u);
}

TEST(HexWorldViewConfig, SameLabelFromTwoOwnersIsQualifiedBoth)
{
    TestOffer worldGen({ { "terrain.temperature", "Climate" } });
    TestOffer weather({ { "weather.temperature", "Weather" } });
    const std::vector<HexWorldOfferSource> src = { { &worldGen, "World Generation" }, { &weather, "Weather" } };
    const auto r = Load(R"({"fields":[{"id":"terrain.temperature","label":"Temperature"},{"id":"weather.temperature","label":"Temperature"}]})", src);
    ASSERT_EQ(r.layers.size(), 2u);
    EXPECT_EQ(r.layers[0].label, "Temperature (World Generation)");
    EXPECT_EQ(r.layers[1].label, "Temperature (Weather)");
}

TEST(HexWorldViewConfig, SameLabelSameOwnerIsNotQualified)
{
    TestOffer sim({ { "a.one", "G" }, { "a.two", "G" } });
    const auto r = Load(R"({"fields":[{"id":"a.one","label":"Same"},{"id":"a.two","label":"Same"}]})", OneSource(sim));
    ASSERT_EQ(r.layers.size(), 2u);
    EXPECT_EQ(r.layers[0].label, "Same");
}

TEST(HexWorldViewConfig, SidecarEventEntriesAreNeverLayers)
{
    SchemaFixture f;
    ASSERT_TRUE(f.Add(kLayersSidecar, "layers.schema.json"));
    f.Publish();
    TestOffer sim({ { "weather.moisture", "Weather" }, { "weather.storm", "Weather" } });
    const auto r = Load(R"({"sidecar":"test.layers","fields":[
        {"id":"weather.moisture","key":"moisture"},{"id":"weather.storm"}]})", OneSource(sim, "Weather"), f.service.get());
    ASSERT_EQ(r.layers.size(), 1u);
    EXPECT_EQ(r.layers[0].id, "weather.moisture");
    EXPECT_EQ(r.FindLayer("weather.storm"), nullptr);
    EXPECT_EQ(r.Count(ViewConfigIssue::EventEntrySkipped), 1u);
    EXPECT_EQ(r.ErrorCount(), 0u);
}

TEST(HexWorldViewConfig, SidecarValuesWinOverConfig)
{
    SchemaFixture f;
    ASSERT_TRUE(f.Add(kLayersSidecar, "layers.schema.json"));
    f.Publish();
    TestOffer sim({ { "weather.moisture", "Weather" } });
    const auto r = Load(R"({"sidecar":"test.layers","fields":[
        {"id":"weather.moisture","key":"moisture","label":"Cfg label","hotkey":"x","min":5,"max":9,"ramp":"cfg.ramp"}]})",
        OneSource(sim, "Weather"), f.service.get());
    ASSERT_EQ(r.layers.size(), 1u);
    const HexWorldViewLayer& l = r.layers[0];
    EXPECT_TRUE(l.fromSidecar);
    EXPECT_EQ(l.label, "Moisture");
    EXPECT_EQ(l.hotkey, "m");
    EXPECT_EQ(l.ramp, "sequential.blue");
    ASSERT_TRUE(l.hasRange);
    EXPECT_FLOAT_EQ(l.min, 0.0f);
    EXPECT_FLOAT_EQ(l.max, 1.0f);
}

TEST(HexWorldViewConfig, ConfigFillsOnlyWhatSidecarLacks)
{
    SchemaFixture f;
    ASSERT_TRUE(f.Add(kLayersSidecar, "layers.schema.json"));
    f.Publish();
    TestOffer sim({ { "weather.pressure", "Weather" } });
    const auto r = Load(R"({"sidecar":"test.layers","fields":[
        {"id":"weather.pressure","key":"pressure","hotkey":"p","ramp":"cfg.ramp","default":0.25}]})",
        OneSource(sim, "Weather"), f.service.get());
    ASSERT_EQ(r.layers.size(), 1u);
    EXPECT_EQ(r.layers[0].label, "Pressure");   // sidecar
    EXPECT_EQ(r.layers[0].hotkey, "p");         // sidecar has none: config fills
    EXPECT_EQ(r.layers[0].ramp, "cfg.ramp");
    ASSERT_TRUE(r.layers[0].hasDefault);
    EXPECT_FLOAT_EQ(r.layers[0].defaultValue, 0.25f);
}

TEST(HexWorldViewConfig, NullSchemaUsesConfigValues)
{
    TestOffer sim({ { "weather.moisture", "Weather" } });
    const auto r = Load(R"({"sidecar":"test.layers","fields":[
        {"id":"weather.moisture","label":"Moisture","hotkey":"m","min":0,"max":1,"ramp":"r"}]})", OneSource(sim, "Weather"), nullptr);
    ASSERT_EQ(r.layers.size(), 1u);
    EXPECT_FALSE(r.layers[0].fromSidecar);
    EXPECT_EQ(r.layers[0].label, "Moisture");
    EXPECT_EQ(r.layers[0].hotkey, "m");
    EXPECT_TRUE(r.layers[0].hasRange);
    EXPECT_EQ(r.layers[0].ramp, "r");
}

TEST(HexWorldViewConfig, TweakablesClampedToSidecarRangeAndDefaultFromSidecar)
{
    SchemaFixture f;
    ASSERT_TRUE(f.Add(kTweakSidecarInline, "view.schema.json"));
    f.Publish();
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"tweakables_sidecar":"test.view","terrain_shade":true,
        "tweakables":{"transition_ms":9999},"fields":[{"id":"fake.height"}]})", OneSource(sim), f.service.get());
    EXPECT_TRUE(r.terrainShade);
    ASSERT_TRUE(r.tweakables.transitionMs.present);
    EXPECT_FLOAT_EQ(r.tweakables.transitionMs.value, 2000.0f);
    EXPECT_FLOAT_EQ(r.tweakables.transitionMs.max, 2000.0f);
    ASSERT_TRUE(r.tweakables.shadeStrength.present);
    EXPECT_FLOAT_EQ(r.tweakables.shadeStrength.value, 0.5f);   // sidecar default
    EXPECT_FALSE(r.tweakables.overlayAlpha.present);           // no sidecar entry, no config value, no literal
}

TEST(HexWorldViewConfig, TweakablesWithoutSchemaHaveNoInventedDefaults)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"tweakables":{"shade_strength":{"value":3,"min":0,"max":1}},"fields":[{"id":"fake.height"}]})", OneSource(sim));
    EXPECT_FALSE(r.tweakables.transitionMs.present);
    EXPECT_FALSE(r.tweakables.markerScale.present);
    ASSERT_TRUE(r.tweakables.shadeStrength.present);
    EXPECT_FLOAT_EQ(r.tweakables.shadeStrength.value, 1.0f);   // config-supplied range clamps
}

TEST(HexWorldViewConfig, EmptyConfigHasNoLayersAndFlagsError)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"fields":[]})", OneSource(sim));
    EXPECT_FALSE(r.loaded);
    EXPECT_TRUE(r.layers.empty());
    EXPECT_EQ(r.Count(ViewConfigIssue::NoLayers), 1u);
    EXPECT_GE(r.ErrorCount(), 1u);
}

TEST(HexWorldViewConfig, MissingFileIsFlagged)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto src = OneSource(sim);
    const auto r = HexWorldViewConfig::LoadFromFile("no/such/view.json", src.data(), 1, nullptr, HexWorldViewConfig::DefaultReservedKeys());
    EXPECT_FALSE(r.loaded);
    EXPECT_EQ(r.Count(ViewConfigIssue::FileUnreadable), 1u);
}

TEST(HexWorldViewConfig, ShippedTweakablesSidecarLoads)
{
    // Repo-relative, found by walking up from this source file (same approach as BiomeTestRegistry).
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__)).parent_path();
    std::filesystem::path file;
    for (int i = 0; i < 8 && !dir.empty(); ++i, dir = dir.parent_path())
    {
        const std::filesystem::path candidate = dir / "Draoi/HexWorld/DraoiHexWorldView/Testing/Data/view.schema.json";
        if (std::filesystem::exists(candidate)) { file = candidate; break; }
    }
    std::ifstream in(file);
    ASSERT_TRUE(in.good());
    std::stringstream ss;
    ss << in.rdbuf();
    SchemaFixture f;
    ASSERT_TRUE(f.Add(ss.str(), "view.schema.json"));
    f.Publish();
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto r = Load(R"({"tweakables_sidecar":"draoi.hexworld.view","tweakables":{"overlay_alpha":7},"fields":[{"id":"fake.height"}]})",
                        OneSource(sim), f.service.get());
    EXPECT_FLOAT_EQ(r.tweakables.overlayAlpha.value, 1.0f);
    EXPECT_FLOAT_EQ(r.tweakables.transitionMs.value, 0.0f);
    EXPECT_FLOAT_EQ(r.tweakables.markerScale.min, 0.25f);
}

TEST(HexWorldViewConfig, SchemaKeyIsSidecarForSlashKeyOnlyWhenASidecarIsNamed)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    const auto named = Load(R"({"sidecar":"cow.worldgen.layers","fields":[{"id":"fake.height","key":"relief"},{"id":"fake.biome"}]})", OneSource(sim));
    ASSERT_EQ(named.layers.size(), 2u);
    EXPECT_EQ(named.layers[0].schemaKey, "cow.worldgen.layers/relief");
    EXPECT_EQ(named.layers[1].schemaKey, "cow.worldgen.layers/fake.biome");
    const auto bare = Load(R"({"fields":[{"id":"fake.height"}]})", OneSource(sim));
    ASSERT_EQ(bare.layers.size(), 1u);
    EXPECT_TRUE(bare.layers[0].schemaKey.empty());
}
