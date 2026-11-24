// A4 Weather Feature 6 (presets-and-regression.plan.md): weather preset types, loader, rejection table, shipped files.
#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorld/CellSelector.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/WeatherPreset.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using Dia::Core::StringCRC;
    using Draoi::HexWorld::FieldReader;
    using Draoi::HexWorld::SelectorError;
    using Draoi::HexWorld::WorldCellFields;
    using namespace Draoi::HexWorld::Weather;

    Json::Value Parse(const std::string& text)
    {
        Json::Value v;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, v)) << text;
        return v;
    }

    // Covers every clause: a derived field, selectors over terrain and derived, and all four forcing shapes.
    const char* kBase = R"({
      "format": "cow.weather_preset",
      "version": 1,
      "name": "unit_preset",
      "season": "Autumn",
      "derived": {
        "dist_water": { "distance": { "from": "water" } }
      },
      "selectors": {
        "water": { "op": "!=", "slot": "terrain", "field": "water_source", "value": 0 },
        "high":  { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.6 },
        "near":  { "op": "<=", "slot": "derived", "field": "dist_water", "value": 3 }
      },
      "fills": [
        { "field": "moisture",        "value": 0.8, "where": "near" },
        { "field": "pressureAnomaly", "value": -0.25, "where": "all" },
        { "field": "windDirection",   "value": 3.0, "where": "high" }
      ],
      "forcings": [
        { "kind": "PressureHold", "where": "near", "value": 0.2, "weeks": 6 },
        { "kind": "WindOverride", "where": "high", "angleDegrees": 270, "speed": 0.7, "weeks": 0 },
        { "kind": "WindOverride", "where": "near", "direction": "inland",  "speed": 0.5, "weeks": 4 },
        { "kind": "WindOverride", "where": "near", "direction": "seaward", "speed": 0.5, "weeks": 4 }
      ],
      "parameters": { "solar.cloud_decay": 0.3 }
    })";

    WeatherPreset Sentinel()
    {
        WeatherPreset p;
        p.name.SetText("sentinel");
        p.season = Season::Winter;
        PresetFill fill;
        fill.field = WeatherField::SnowPack;
        fill.value = 0.5f;
        p.fills.Reserve(1);   // DynamicArray does not grow on Add
        p.fills.Add(fill);
        return p;
    }

    void ExpectUntouched(const WeatherPreset& p)
    {
        EXPECT_STREQ("sentinel", p.name.AsCStr());
        EXPECT_EQ(Season::Winter, p.season);
        ASSERT_EQ(1u, p.fills.Size());
        EXPECT_EQ(WeatherField::SnowPack, p.fills[0u].field);
        EXPECT_EQ(0u, p.forcings.Size());
        EXPECT_EQ(1u, p.selectors.SelectorCount());   // only the predefined `all`
        EXPECT_TRUE(p.parameters.isNull());
    }

    // Offending key must appear in the error key or reason.
    ::testing::AssertionResult Names(const PresetError& err, const char* needle)
    {
        if (std::strstr(err.key.AsCStr(), needle) || std::strstr(err.reason.AsCStr(), needle))
            return ::testing::AssertionSuccess();
        return ::testing::AssertionFailure() << "'" << needle << "' not in key '" << err.key.AsCStr() << "' / reason '"
                                              << err.reason.AsCStr() << "'";
    }

    // ---- loading shipped files ---------------------------------------------------------------------------------

    std::string FindShippedFile(const char* relative)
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
        return {};
    }

    bool ReadJsonFile(const char* relative, Json::Value& out, std::string& path)
    {
        path = FindShippedFile(relative);
        std::ifstream in(path, std::ios::binary);
        if (path.empty() || !in.good()) return false;
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Reader reader;
        return reader.parse(ss.str(), out);
    }

    float ArrayFloat(const void* ctx, uint32_t cell) { return static_cast<const float*>(ctx)[cell]; }

    const char* const kShipped[] = { "coastal_storm", "rain_shadow", "winter_snow", "spring_melt", "drought" };
}

// ---- valid path -----------------------------------------------------------------------------------------------

TEST(WeatherPresetLoad, ValidDocumentLoadsEveryPart)
{
    WeatherPreset p;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(Parse(kBase), p, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();

    EXPECT_STREQ("unit_preset", p.name.AsCStr());
    EXPECT_EQ(Season::Autumn, p.season);

    // `all` plus the three declared selectors; one derived field.
    EXPECT_EQ(4u, p.selectors.SelectorCount());
    EXPECT_EQ(1u, p.selectors.DerivedCount());
    EXPECT_GE(p.selectors.FindSelector(StringCRC("near")), 1);

    ASSERT_EQ(3u, p.fills.Size());
    EXPECT_EQ(WeatherField::Moisture, p.fills[0u].field);
    EXPECT_FLOAT_EQ(0.8f, p.fills[0u].value);
    EXPECT_EQ(static_cast<uint32_t>(p.selectors.FindSelector(StringCRC("near"))), p.fills[0u].selector);
    EXPECT_STREQ("near", p.fills[0u].selectorName.AsCStr());
    EXPECT_EQ(WeatherField::PressureAnomaly, p.fills[1u].field);
    EXPECT_FLOAT_EQ(-0.25f, p.fills[1u].value);
    EXPECT_EQ(0u, p.fills[1u].selector);   // `all`
    EXPECT_EQ(WeatherField::WindDirection, p.fills[2u].field);

    ASSERT_EQ(4u, p.forcings.Size());
    EXPECT_EQ(ForcingKind::PressureHold, p.forcings[0u].kind);
    EXPECT_FLOAT_EQ(0.2f, p.forcings[0u].value);
    EXPECT_EQ(6u, p.forcings[0u].weeks);

    EXPECT_EQ(ForcingKind::WindOverride, p.forcings[1u].kind);
    EXPECT_EQ(WindDirectionSpec::Absolute, p.forcings[1u].direction);
    EXPECT_NEAR(4.71238898f, p.forcings[1u].angleRadians, 1e-5f);   // 270 degrees
    EXPECT_FLOAT_EQ(0.7f, p.forcings[1u].speed);
    EXPECT_EQ(0u, p.forcings[1u].weeks);

    EXPECT_EQ(WindDirectionSpec::Inland, p.forcings[2u].direction);
    EXPECT_EQ(4u, p.forcings[2u].weeks);
    EXPECT_EQ(WindDirectionSpec::Seaward, p.forcings[3u].direction);

    ASSERT_TRUE(p.parameters.isObject());
    EXPECT_NEAR(0.3, p.parameters["solar.cloud_decay"].asDouble(), 1e-9);
}

TEST(WeatherPresetLoad, NegativeAndLargeAnglesWrapIntoZeroToTwoPi)
{
    Json::Value doc = Parse(kBase);
    doc["forcings"][1u]["angleDegrees"] = -90;
    doc["forcings"][2u]["direction"] = "inland";
    WeatherPreset p;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(doc, p, err));
    EXPECT_NEAR(4.71238898f, p.forcings[1u].angleRadians, 1e-5f);   // -90 == 270

    doc["forcings"][1u]["angleDegrees"] = 450;
    WeatherPreset q;
    ASSERT_TRUE(LoadWeatherPreset(doc, q, err));
    EXPECT_NEAR(1.57079633f, q.forcings[1u].angleRadians, 1e-5f);   // 450 == 90
}

TEST(WeatherPresetLoad, OptionalBlocksMayBeOmitted)
{
    Json::Value doc = Parse(kBase);
    doc.removeMember("fills");
    doc.removeMember("forcings");
    doc.removeMember("parameters");
    doc.removeMember("derived");
    doc.removeMember("selectors");
    WeatherPreset p;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << err.reason.AsCStr();
    EXPECT_EQ(0u, p.fills.Size());
    EXPECT_EQ(0u, p.forcings.Size());
    EXPECT_EQ(1u, p.selectors.SelectorCount());
    EXPECT_TRUE(p.parameters.isNull());
}

TEST(WeatherPresetLoad, EverySeasonAndForcingKindParses)
{
    const char* seasons[] = { "Spring", "Summer", "Autumn", "Winter" };
    for (uint32_t i = 0; i < 4; ++i)
    {
        Json::Value doc = Parse(kBase);
        doc["season"] = seasons[i];
        WeatherPreset p;
        PresetError err;
        ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << seasons[i];
        EXPECT_EQ(static_cast<Season>(i), p.season);
    }
    const struct { const char* name; ForcingKind kind; } kinds[] = {
        { "PressureHold", ForcingKind::PressureHold }, { "MoistureHold", ForcingKind::MoistureHold }, { "Rain", ForcingKind::Rain } };
    for (const auto& k : kinds)
    {
        Json::Value doc = Parse(kBase);
        doc["forcings"][0u]["kind"] = k.name;
        WeatherPreset p;
        PresetError err;
        ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << k.name << ": " << err.reason.AsCStr();
        EXPECT_EQ(k.kind, p.forcings[0u].kind);
    }
}

TEST(WeatherPresetLoad, FillRangesAreInclusiveAndPerField)
{
    struct Case { const char* field; double value; bool ok; };
    const Case cases[] = {
        { "moisture", 0.0, true },        { "moisture", 1.0, true },        { "moisture", -0.01, false },
        { "pressureAnomaly", -0.5, true }, { "pressureAnomaly", 0.5, true }, { "pressureAnomaly", 0.51, false },
        { "pressureAnomaly", -0.51, false },
        { "windDirection", 0.0, true },   { "windDirection", 6.28, true },  { "windDirection", 6.2832, false },
        { "windDirection", -0.1, false },
        { "waterToGround", 2.0, true },   { "waterToGround", 2.1, false },
    };
    for (const Case& c : cases)
    {
        Json::Value doc = Parse(kBase);
        doc["fills"][0u]["field"] = c.field;
        doc["fills"][0u]["value"] = c.value;
        WeatherPreset p;
        PresetError err;
        EXPECT_EQ(c.ok, LoadWeatherPreset(doc, p, err)) << c.field << " = " << c.value;
        if (!c.ok) EXPECT_TRUE(Names(err, "fills[0].value"));
    }
}

TEST(WeatherPresetLoad, AllTenFieldNamesAreRecognised)
{
    const char* names[] = { "moisture", "temperature", "pressure", "windDirection", "windSpeed", "precipitation",
                            "cloudCover", "waterToGround", "snowPack", "pressureAnomaly" };
    for (uint32_t i = 0; i < kWeatherFieldCount; ++i)
    {
        EXPECT_STREQ(names[i], WeatherFieldName(static_cast<WeatherField>(i)));
        Json::Value doc = Parse(kBase);
        doc["fills"][0u]["field"] = names[i];
        doc["fills"][0u]["value"] = 0.1;
        WeatherPreset p;
        PresetError err;
        EXPECT_TRUE(LoadWeatherPreset(doc, p, err)) << names[i] << ": " << err.reason.AsCStr();
    }
}

TEST(WeatherPresetLoad, ExplicitFieldContextOverloadValidatesAgainstIt)
{
    // A context that lacks terrain.water_source rejects a preset selecting on it.
    WorldCellFields fields;
    FieldReader zero{};
    zero.getFloat = [](const void*, uint32_t) { return 0.0f; };
    fields.Register(StringCRC("terrain"), StringCRC("elevation"), zero);
    WeatherPreset p;
    PresetError err;
    EXPECT_FALSE(LoadWeatherPreset(Parse(kBase), fields, p, err));
    EXPECT_TRUE(Names(err, "selectors.water"));

    RegisterPresetFieldVocabulary(fields);
    EXPECT_TRUE(LoadWeatherPreset(Parse(kBase), fields, p, err)) << err.reason.AsCStr();
}

// ---- rejection table ------------------------------------------------------------------------------------------

namespace
{
    struct Rejection
    {
        const char* label;
        std::function<void(Json::Value&)> edit;
        const char* key;        // must appear in the error key or reason
        const char* reasonPart; // optional extra substring of the reason (nullptr = none)
    };

    std::vector<Rejection> Rejections()
    {
        std::vector<Rejection> r;
        r.push_back({ "unknown top-level key", [](Json::Value& d) { d["bogus"] = 1; }, "bogus", nullptr });
        r.push_back({ "unknown key in a fill", [](Json::Value& d) { d["fills"][0u]["extra"] = 1; }, "fills[0].extra", nullptr });
        r.push_back({ "unknown key in a forcing", [](Json::Value& d) { d["forcings"][2u]["extra"] = 1; }, "forcings[2].extra", nullptr });
        r.push_back({ "selector with unknown field", [](Json::Value& d) { d["selectors"]["high"]["field"] = "nope"; }, "selectors.high", nullptr });
        r.push_back({ "selector with unknown slot", [](Json::Value& d) { d["selectors"]["high"]["slot"] = "nowhere"; }, "selectors.high", nullptr });
        r.push_back({ "fill names an unknown selector", [](Json::Value& d) { d["fills"][0u]["where"] = "ghost"; }, "fills[0].where", "ghost" });
        r.push_back({ "forcing names an unknown selector", [](Json::Value& d) { d["forcings"][1u]["where"] = "ghost"; }, "forcings[1].where", "ghost" });
        r.push_back({ "derived-field cycle", [](Json::Value& d)
            {
                d["derived"]["da"] = Parse(R"({ "distance": { "from": "sa" } })");
                d["derived"]["db"] = Parse(R"({ "distance": { "from": "sb" } })");
                d["selectors"]["sa"] = Parse(R"({ "op": "<=", "slot": "derived", "field": "db", "value": 3 })");
                d["selectors"]["sb"] = Parse(R"({ "op": "<=", "slot": "derived", "field": "da", "value": 3 })");
            }, "derived.", "cycle" });
        r.push_back({ "fill value above range", [](Json::Value& d) { d["fills"][0u]["value"] = 1.5; }, "fills[0].value", nullptr });
        r.push_back({ "fill value below range", [](Json::Value& d) { d["fills"][1u]["value"] = -0.6; }, "fills[1].value", nullptr });
        r.push_back({ "windDirection fill at 2pi", [](Json::Value& d) { d["fills"][2u]["value"] = 6.2831854; }, "fills[2].value", nullptr });
        r.push_back({ "fill value not a number", [](Json::Value& d) { d["fills"][0u]["value"] = "high"; }, "fills[0].value", nullptr });
        r.push_back({ "unknown fill field", [](Json::Value& d) { d["fills"][0u]["field"] = "humidity"; }, "fills[0].field", "humidity" });
        r.push_back({ "fill missing where", [](Json::Value& d) { d["fills"][0u].removeMember("where"); }, "fills[0].where", nullptr });
        r.push_back({ "unknown forcing kind", [](Json::Value& d) { d["forcings"][0u]["kind"] = "Hail"; }, "forcings[0].kind", "Hail" });
        r.push_back({ "wrong format", [](Json::Value& d) { d["format"] = "cow.weather_params"; }, "format", nullptr });
        r.push_back({ "missing format", [](Json::Value& d) { d.removeMember("format"); }, "format", nullptr });
        r.push_back({ "wrong version", [](Json::Value& d) { d["version"] = 2; }, "version", nullptr });
        r.push_back({ "weeks missing on a non-wind forcing", [](Json::Value& d) { d["forcings"][0u].removeMember("weeks"); }, "forcings[0].weeks", nullptr });
        r.push_back({ "weeks 0 on a non-wind forcing", [](Json::Value& d) { d["forcings"][0u]["weeks"] = 0; }, "forcings[0].weeks", nullptr });
        r.push_back({ "negative weeks", [](Json::Value& d) { d["forcings"][1u]["weeks"] = -1; }, "forcings[1].weeks", nullptr });
        r.push_back({ "fractional weeks", [](Json::Value& d) { d["forcings"][0u]["weeks"] = 2.5; }, "forcings[0].weeks", nullptr });
        r.push_back({ "wind override with both angleDegrees and direction", [](Json::Value& d) { d["forcings"][1u]["direction"] = "inland"; }, "direction", "not both" });
        r.push_back({ "wind override with neither", [](Json::Value& d) { d["forcings"][1u].removeMember("angleDegrees"); }, "forcings[1].direction", "angleDegrees or direction" });
        r.push_back({ "wind direction other than inland/seaward", [](Json::Value& d) { d["forcings"][2u]["direction"] = "north"; }, "forcings[2].direction", "north" });
        r.push_back({ "wind override speed out of range", [](Json::Value& d) { d["forcings"][1u]["speed"] = 1.5; }, "forcings[1].speed", nullptr });
        r.push_back({ "wind override missing speed", [](Json::Value& d) { d["forcings"][1u].removeMember("speed"); }, "forcings[1].speed", nullptr });
        r.push_back({ "wind override with a value", [](Json::Value& d) { d["forcings"][1u]["value"] = 0.5; }, "forcings[1].value", nullptr });
        r.push_back({ "angle on a non-wind forcing", [](Json::Value& d) { d["forcings"][0u]["angleDegrees"] = 10; }, "forcings[0].angleDegrees", nullptr });
        r.push_back({ "non-wind forcing missing value", [](Json::Value& d) { d["forcings"][0u].removeMember("value"); }, "forcings[0].value", nullptr });
        r.push_back({ "non-wind forcing value out of range", [](Json::Value& d) { d["forcings"][0u]["value"] = 1.2; }, "forcings[0].value", nullptr });
        r.push_back({ "climate block", [](Json::Value& d) { d["climate"] = Parse(R"({ "cycles": {} })"); }, "climate", "not yet supported" });
        r.push_back({ "parameters not an object", [](Json::Value& d) { d["parameters"] = 3; }, "parameters", nullptr });
        r.push_back({ "unknown season", [](Json::Value& d) { d["season"] = "Monsoon"; }, "season", "Monsoon" });
        r.push_back({ "lower-case season", [](Json::Value& d) { d["season"] = "autumn"; }, "season", nullptr });
        r.push_back({ "empty name", [](Json::Value& d) { d["name"] = ""; }, "name", nullptr });
        r.push_back({ "fills not an array", [](Json::Value& d) { d["fills"] = Parse("{}"); }, "fills", nullptr });
        r.push_back({ "forcings not an array", [](Json::Value& d) { d["forcings"] = 1; }, "forcings", nullptr });
        return r;
    }
}

TEST(WeatherPresetLoad, RejectionTableNamesTheOffendingKeyAndLeavesOutputUntouched)
{
    for (const Rejection& row : Rejections())
    {
        SCOPED_TRACE(row.label);
        Json::Value doc = Parse(kBase);
        row.edit(doc);

        WeatherPreset out = Sentinel();
        PresetError err;
        EXPECT_FALSE(LoadWeatherPreset(doc, out, err));
        EXPECT_TRUE(Names(err, row.key));
        if (row.reasonPart) EXPECT_NE(nullptr, std::strstr(err.reason.AsCStr(), row.reasonPart)) << err.reason.AsCStr();
        ExpectUntouched(out);
    }
}

TEST(WeatherPresetLoad, ClimateKeyIsRejectedEvenWhenEverythingElseIsValidAndNothingElseIsReportedFirst)
{
    Json::Value doc = Parse(kBase);
    doc["climate"] = Parse(R"({ "cycles": { "enso": { "enabled": true } } })");
    doc["bogus"] = 1;   // would otherwise be the first error
    WeatherPreset out = Sentinel();
    PresetError err;
    EXPECT_FALSE(LoadWeatherPreset(doc, out, err));
    EXPECT_STREQ("climate", err.key.AsCStr());
    EXPECT_NE(nullptr, std::strstr(err.reason.AsCStr(), "not yet supported"));
}

TEST(WeatherPresetLoad, NonObjectDocumentIsRejected)
{
    WeatherPreset out = Sentinel();
    PresetError err;
    EXPECT_FALSE(LoadWeatherPreset(Parse("[1,2]"), out, err));
    ExpectUntouched(out);
}

TEST(WeatherPresetLoad, FailureAfterEarlierPartsParsedStillLeavesOutputUntouched)
{
    // The last forcing is the bad one: fills and the earlier forcings were already built into the local.
    Json::Value doc = Parse(kBase);
    doc["forcings"][3u]["direction"] = "sideways";
    WeatherPreset out = Sentinel();
    PresetError err;
    EXPECT_FALSE(LoadWeatherPreset(doc, out, err));
    EXPECT_TRUE(Names(err, "forcings[3].direction"));
    ExpectUntouched(out);
}

// ---- shipped files --------------------------------------------------------------------------------------------

TEST(WeatherPresetShipped, CatalogueListsAllFivePresets)
{
    Json::Value catalogue;
    std::string path;
    ASSERT_TRUE(ReadJsonFile("assets.catalogue.json", catalogue, path)) << path;
    for (const char* name : kShipped)
    {
        const std::string id = std::string("json.weather_preset_") + name;
        const std::string source = std::string("Global/Weather/Presets/") + name + ".weather_preset.json";
        bool found = false;
        for (const Json::Value& asset : catalogue["assets"])
        {
            if (asset["id"].asString() == id)
            {
                found = true;
                EXPECT_EQ(source, asset["source_path"].asString());
                EXPECT_EQ("json", asset["type"].asString());
            }
        }
        EXPECT_TRUE(found) << id;
    }
}

TEST(WeatherPresetShipped, AllFivePresetsLoadWithTheirFileNames)
{
    // TODO: loads by path; the asset catalogue / PathStore is exercised by the catalogue-listing test above, not at runtime.
    const Season expectedSeason[] = { Season::Autumn, Season::Autumn, Season::Winter, Season::Spring, Season::Summer };
    uint32_t i = 0;
    for (const char* name : kShipped)
    {
        SCOPED_TRACE(name);
        Json::Value doc;
        std::string path;
        ASSERT_TRUE(ReadJsonFile((std::string("Global/Weather/Presets/") + name + ".weather_preset.json").c_str(), doc, path)) << path;

        WeatherPreset p;
        PresetError err;
        ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();
        EXPECT_STREQ(name, p.name.AsCStr());
        EXPECT_EQ(expectedSeason[i], p.season);
        EXPECT_GE(p.fills.Size(), 1u);
        EXPECT_TRUE(p.parameters.isNull());   // none of the shipped presets carries a parameters block
        ++i;
    }
}

TEST(WeatherPresetShipped, ForcingsMatchTheGddTable)
{
    auto load = [](const char* name, WeatherPreset& p)
    {
        Json::Value doc;
        std::string path;
        ASSERT_TRUE(ReadJsonFile((std::string("Global/Weather/Presets/") + name + ".weather_preset.json").c_str(), doc, path));
        PresetError err;
        ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << err.reason.AsCStr();
    };

    WeatherPreset storm;
    load("coastal_storm", storm);
    ASSERT_EQ(2u, storm.forcings.Size());
    EXPECT_EQ(ForcingKind::PressureHold, storm.forcings[0u].kind);
    EXPECT_FLOAT_EQ(0.2f, storm.forcings[0u].value);
    EXPECT_EQ(6u, storm.forcings[0u].weeks);
    EXPECT_EQ(WindDirectionSpec::Inland, storm.forcings[1u].direction);
    EXPECT_EQ(6u, storm.forcings[1u].weeks);

    WeatherPreset shadow;
    load("rain_shadow", shadow);
    ASSERT_EQ(1u, shadow.forcings.Size());
    EXPECT_EQ(ForcingKind::WindOverride, shadow.forcings[0u].kind);
    EXPECT_NEAR(4.71238898f, shadow.forcings[0u].angleRadians, 1e-5f);
    EXPECT_FLOAT_EQ(0.7f, shadow.forcings[0u].speed);
    EXPECT_EQ(0u, shadow.forcings[0u].weeks);

    WeatherPreset drought;
    load("drought", drought);
    ASSERT_EQ(2u, drought.forcings.Size());
    EXPECT_FLOAT_EQ(0.8f, drought.forcings[0u].value);
    EXPECT_EQ(8u, drought.forcings[0u].weeks);
    EXPECT_EQ(WindDirectionSpec::Inland, drought.forcings[1u].direction);

    WeatherPreset winter, melt;
    load("winter_snow", winter);
    load("spring_melt", melt);
    EXPECT_EQ(0u, winter.forcings.Size());
    EXPECT_EQ(0u, melt.forcings.Size());
}

TEST(WeatherPresetShipped, SelectorsValidateAgainstWorldCellFieldsAndResolve)
{
    // A real (array-backed) elevation ramp over 20 cells: spring_melt's high/low selectors partition it at 0.6.
    float elevation[20];
    for (uint32_t i = 0; i < 20; ++i) elevation[i] = static_cast<float>(i) / 20.0f;
    float zero[20] = {};
    WorldCellFields fields;
    FieldReader elev{}; elev.getFloat = &ArrayFloat; elev.ctx = elevation;
    FieldReader flat{}; flat.getFloat = &ArrayFloat; flat.ctx = zero;
    fields.Register(StringCRC("terrain"), StringCRC("elevation"), elev);
    fields.Register(StringCRC("terrain"), StringCRC("latitude"), flat);
    fields.Register(StringCRC("terrain"), StringCRC("water_source"), flat);
    fields.Register(StringCRC("terrain"), StringCRC("flow_direction"), flat);

    for (const char* name : kShipped)
    {
        SCOPED_TRACE(name);
        Json::Value doc;
        std::string path;
        ASSERT_TRUE(ReadJsonFile((std::string("Global/Weather/Presets/") + name + ".weather_preset.json").c_str(), doc, path));
        WeatherPreset p;
        PresetError err;
        EXPECT_TRUE(LoadWeatherPreset(doc, fields, p, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();
    }

    Json::Value doc;
    std::string path;
    ASSERT_TRUE(ReadJsonFile("Global/Weather/Presets/spring_melt.weather_preset.json", doc, path));
    WeatherPreset melt;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(doc, fields, melt, err));
    SelectorError se;
    ASSERT_TRUE(melt.selectors.Resolve(fields, 20, se)) << se.reason.AsCStr();
    const int high = melt.selectors.FindSelector(StringCRC("high"));
    const int low = melt.selectors.FindSelector(StringCRC("low"));
    ASSERT_GE(high, 0);
    ASSERT_GE(low, 0);
    EXPECT_EQ(8u, melt.selectors.ResolvedCount(static_cast<uint32_t>(high)));   // cells 12..19 (elevation >= 0.6)
    EXPECT_EQ(12u, melt.selectors.ResolvedCount(static_cast<uint32_t>(low)));
}
