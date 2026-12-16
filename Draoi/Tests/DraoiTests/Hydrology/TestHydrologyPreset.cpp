#include <gtest/gtest.h>
#include <DraoiHexWorldHydrology/HydrologyPreset.h>
#include <DraoiHexWorld/WorldCellFields.h>

#include <cstring>

using namespace Draoi::HexWorld::Hydrology;

namespace
{
    const char* kValidPreset = R"({
        "format": "draoi.hydro_preset", "version": 1,
        "name": "melt_pulse",
        "startWeek": 7,
        "derived": {
            "dist_river": { "distance": { "from": "rivers" } }
        },
        "selectors": {
            "mountains": { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.6 },
            "rivers":    { "op": "==", "slot": "terrain", "field": "is_river", "value": 1 }
        },
        "fills": [
            { "field": "glacier", "value": 0.25, "where": "all" },
            { "field": "soilMoisture", "fraction": 0.8, "where": "rivers" }
        ],
        "basinFill": [ { "where": "mountains", "fraction": 0.5 } ],
        "phases": [
            { "weeks": 13,
              "temperature": { "base": 0.1, "seasonAmplitude": 0.2 },
              "snowPack": { "base": 0.0, "where": [ { "selector": "mountains", "value": 0.9 }, { "selector": "rivers", "value": 0.4 } ] },
              "waterToGround": { "base": 0.02, "seasonAmplitude": 0.01 } },
            { "weeks": 26, "temperature": { "base": 0.6 }, "waterToGround": { "base": 0.03 },
              "glacierInput": { "base": 0.05 },
              "melt": { "where": "mountains", "perWeek": 0.15, "weeks": 6 } }
        ]
    })";

    bool Parse(const char* text, Json::Value& out)
    {
        Json::Reader reader;
        return reader.parse(text, out);
    }
}

TEST(HydrologyPreset, FormatId)
{
    EXPECT_STREQ(kHydrologyPresetFormat, "draoi.hydro_preset");
    EXPECT_EQ(kHydrologyPresetVersion, 1);
}

TEST(HydrologyPreset, LoadsValidPresetWithoutSimulation)
{
    Json::Value doc;
    ASSERT_TRUE(Parse(kValidPreset, doc));
    HydrologyPreset p;
    PresetError err;
    ASSERT_TRUE(LoadHydrologyPreset(doc, p, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();

    EXPECT_STREQ(p.name.AsCStr(), "melt_pulse");
    EXPECT_EQ(p.startWeek, 7u);
    EXPECT_EQ(p.selectors.SelectorCount(), 3u);   // all + 2 declared
    EXPECT_EQ(p.selectors.DerivedCount(), 1u);
    const uint32_t mountains = static_cast<uint32_t>(p.selectors.FindSelector(Dia::Core::StringCRC("mountains")));
    const uint32_t rivers = static_cast<uint32_t>(p.selectors.FindSelector(Dia::Core::StringCRC("rivers")));

    ASSERT_EQ(p.fills.Size(), 2u);
    EXPECT_EQ(p.fills[0].field, HydroFillField::Glacier);
    EXPECT_FALSE(p.fills[0].isFraction);
    EXPECT_FLOAT_EQ(p.fills[0].value, 0.25f);
    EXPECT_EQ(p.fills[0].selector, 0u);   // "all"
    EXPECT_STREQ(p.fills[0].selectorName.AsCStr(), "all");
    EXPECT_EQ(p.fills[1].field, HydroFillField::SoilMoisture);
    EXPECT_TRUE(p.fills[1].isFraction);
    EXPECT_FLOAT_EQ(p.fills[1].value, 0.8f);
    EXPECT_EQ(p.fills[1].selector, rivers);

    ASSERT_EQ(p.basinFills.Size(), 1u);
    EXPECT_EQ(p.basinFills[0].selector, mountains);
    EXPECT_FLOAT_EQ(p.basinFills[0].fraction, 0.5f);

    ASSERT_EQ(p.phases.Size(), 2u);
    const PresetPhase& a = p.phases[0];
    EXPECT_EQ(a.weeks, 13u);
    EXPECT_TRUE(a.temperature.present);
    EXPECT_FLOAT_EQ(a.temperature.base, 0.1f);
    EXPECT_TRUE(a.temperature.hasSeasonAmplitude);
    EXPECT_FLOAT_EQ(a.temperature.seasonAmplitude, 0.2f);
    EXPECT_TRUE(a.snowPack.present);
    EXPECT_FLOAT_EQ(a.snowPack.base, 0.0f);
    EXPECT_FALSE(a.snowPack.hasSeasonAmplitude);
    ASSERT_EQ(a.snowPack.whereCount, 2u);
    EXPECT_EQ(a.snowPack.where[0].selector, mountains);
    EXPECT_FLOAT_EQ(a.snowPack.where[0].value, 0.9f);
    EXPECT_EQ(a.snowPack.where[1].selector, rivers);
    EXPECT_FLOAT_EQ(a.snowPack.where[1].value, 0.4f);
    EXPECT_TRUE(a.waterToGround.present);
    EXPECT_FLOAT_EQ(a.waterToGround.base, 0.02f);
    EXPECT_TRUE(a.waterToGround.hasSeasonAmplitude);
    EXPECT_FLOAT_EQ(a.waterToGround.seasonAmplitude, 0.01f);
    EXPECT_FALSE(a.glacierInput.present);
    EXPECT_FALSE(a.melt.present);

    const PresetPhase& b = p.phases[1];
    EXPECT_EQ(b.weeks, 26u);
    EXPECT_FLOAT_EQ(b.temperature.base, 0.6f);
    EXPECT_FALSE(b.temperature.hasSeasonAmplitude);
    EXPECT_FLOAT_EQ(b.waterToGround.base, 0.03f);
    EXPECT_FALSE(b.snowPack.present);
    EXPECT_TRUE(b.glacierInput.present);
    EXPECT_FLOAT_EQ(b.glacierInput.base, 0.05f);
    EXPECT_TRUE(b.melt.present);
    EXPECT_EQ(b.melt.selector, mountains);
    EXPECT_FLOAT_EQ(b.melt.perWeek, 0.15f);
    EXPECT_EQ(b.melt.weeks, 6u);
}

TEST(HydrologyPreset, LoadsAgainstSuppliedBaseFields)
{
    Json::Value doc;
    ASSERT_TRUE(Parse(kValidPreset, doc));
    Draoi::HexWorld::WorldCellFields fields;
    RegisterHydrologyPresetFieldVocabulary(fields);
    HydrologyPreset p;
    PresetError err;
    EXPECT_TRUE(LoadHydrologyPreset(doc, fields, p, err));
}

TEST(HydrologyPreset, MinimalPresetHasDefaults)
{
    Json::Value doc;
    ASSERT_TRUE(Parse(R"({"format":"draoi.hydro_preset","version":1,"name":"empty"})", doc));
    HydrologyPreset p;
    PresetError err;
    ASSERT_TRUE(LoadHydrologyPreset(doc, p, err));
    EXPECT_EQ(p.startWeek, 0u);
    EXPECT_EQ(p.fills.Size(), 0u);
    EXPECT_EQ(p.phases.Size(), 0u);
    EXPECT_EQ(p.basinFills.Size(), 0u);
}
