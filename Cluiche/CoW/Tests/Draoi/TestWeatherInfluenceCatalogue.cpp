#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    using namespace Draoi::HexWorld::Weather;

    const char* const kDataRel = "Cluiche/Assets/CoW/Global/Weather/influence_kinds.json";
    const char* const kSidecarRel = "Cluiche/Assets/CoW/Global/Weather/influence_kinds.schema.json";

    std::string ReadShipped(const char* rel)
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / rel;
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
        ADD_FAILURE() << "not found: " << rel;
        return std::string();
    }

    Json::Value Parse(const std::string& text)
    {
        Json::Value v;
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream in(text);
        EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
        return v;
    }

    const Json::Value& Sidecar()
    {
        static const Json::Value v = Parse(ReadShipped(kSidecarRel));
        return v;
    }

    Json::Value ShippedData() { return Parse(ReadShipped(kDataRel)); }

    Json::Value OneRow(const std::string& rowBody)
    {
        return Parse("{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":[" + rowBody + "]}");
    }

    const char* const kGoodRow = "{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"sustained\",\"pressure\":-0.2,"
                                 "\"temperature\":0.05,\"moisture\":0.1,\"water\":0.5,\"default_falloff\":\"linear\"}";

    struct Result { bool ok; InfluenceKindError err; InfluenceKindCatalogue cat; };

    Result LoadData(const Json::Value& data)
    {
        Result r;
        r.ok = r.cat.Load(data, Sidecar(), "test_kinds.json", r.err);
        return r;
    }

    void ExpectFail(const Json::Value& data, const char* record, const char* field)
    {
        Result r = LoadData(data);
        EXPECT_FALSE(r.ok);
        EXPECT_STREQ(r.err.file.AsCStr(), "test_kinds.json");
        EXPECT_STREQ(r.err.record.AsCStr(), record);
        EXPECT_STREQ(r.err.field.AsCStr(), field);
        EXPECT_GT(std::strlen(r.err.reason.AsCStr()), 0u);
        const std::string msg = r.err.Message().AsCStr();
        EXPECT_NE(msg.find("test_kinds.json"), std::string::npos);
        EXPECT_NE(msg.find(field), std::string::npos);
        EXPECT_EQ(r.cat.Count(), 0u) << "a failed load must leave the catalogue empty";
    }
}

TEST(WeatherInfluenceCatalogue, ValidFileLoadsAndFindReturnsRow)
{
    Result r = LoadData(OneRow(kGoodRow));
    ASSERT_TRUE(r.ok) << r.err.Message().AsCStr();
    ASSERT_EQ(r.cat.Count(), 1u);
    const InfluenceKindRow* row = r.cat.Find(Dia::Core::StringCRC("gale"));
    ASSERT_NE(row, nullptr);
    EXPECT_EQ(row, &r.cat.At(0));
    EXPECT_STREQ(row->name.AsCStr(), "Gale");
    EXPECT_EQ(row->mode, InfluenceMode::Sustained);
    EXPECT_FLOAT_EQ(row->pressure, -0.2f);
    EXPECT_FLOAT_EQ(row->temperature, 0.05f);
    EXPECT_FLOAT_EQ(row->moisture, 0.1f);
    EXPECT_FLOAT_EQ(row->water, 0.5f);
    EXPECT_EQ(row->defaultFalloff, InfluenceFalloff::Linear);
}

TEST(WeatherInfluenceCatalogue, UnknownIdFindsNull)
{
    Result r = LoadData(OneRow(kGoodRow));
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.cat.Find(Dia::Core::StringCRC("nonesuch")), nullptr);
}

TEST(WeatherInfluenceCatalogue, EmptyKindsArrayLoadsEmpty)
{
    Result r = LoadData(OneRow(""));
    ASSERT_TRUE(r.ok) << r.err.Message().AsCStr();
    EXPECT_EQ(r.cat.Count(), 0u);
}

TEST(WeatherInfluenceCatalogue, DuplicateIdFailsWholeFile)
{
    const std::string two = std::string(kGoodRow) + "," + kGoodRow;
    ExpectFail(OneRow(two), "gale", "id");
}

TEST(WeatherInfluenceCatalogue, EmptyIdFails)
{
    ExpectFail(OneRow("{\"id\":\"\",\"name\":\"X\",\"mode\":\"impulse\"}"), "#0", "id");
}

TEST(WeatherInfluenceCatalogue, MissingIdFails)
{
    ExpectFail(OneRow("{\"name\":\"X\",\"mode\":\"impulse\"}"), "#0", "id");
}

TEST(WeatherInfluenceCatalogue, UnknownModeFails)
{
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"burst\"}"), "gale", "mode");
}

TEST(WeatherInfluenceCatalogue, UnknownFalloffFails)
{
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"default_falloff\":\"cubic\"}"),
               "gale", "default_falloff");
}

TEST(WeatherInfluenceCatalogue, ValueAboveRangeFails)
{
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"pressure\":0.51}"), "gale", "pressure");
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"water\":2.5}"), "gale", "water");
}

TEST(WeatherInfluenceCatalogue, ValueBelowRangeFails)
{
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"moisture\":-0.51}"), "gale", "moisture");
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"temperature\":-9}"), "gale", "temperature");
}

TEST(WeatherInfluenceCatalogue, RangeBoundariesAreInclusive)
{
    Result r = LoadData(OneRow("{\"id\":\"edge\",\"name\":\"E\",\"mode\":\"impulse\",\"pressure\":-0.5,\"temperature\":0.5,"
                               "\"moisture\":-0.5,\"water\":2}"));
    EXPECT_TRUE(r.ok) << r.err.Message().AsCStr();
}

TEST(WeatherInfluenceCatalogue, NonNumericValueFails)
{
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"pressure\":\"high\"}"), "gale", "pressure");
}

TEST(WeatherInfluenceCatalogue, UnknownKeyFails)
{
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"colour\":\"red\"}"), "gale", "colour");
}

TEST(WeatherInfluenceCatalogue, GlobalCapColumnsAreNotPerKindColumns)
{
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"max_strength\":2}"), "gale", "max_strength");
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"max_lifetime_weeks\":4}"), "gale",
               "max_lifetime_weeks");
    ExpectFail(OneRow("{\"id\":\"storm\",\"name\":\"S\",\"mode\":\"impulse\",\"INFLUENCE_STORM_PRESSURE\":-0.3}"), "storm",
               "INFLUENCE_STORM_PRESSURE");
}

TEST(WeatherInfluenceCatalogue, WrongFormatFails)
{
    Json::Value d = OneRow(kGoodRow);
    d["format"] = "cow.something_else";
    ExpectFail(d, "", "format");
}

TEST(WeatherInfluenceCatalogue, WrongVersionFails)
{
    Json::Value d = OneRow(kGoodRow);
    d["version"] = 2;
    ExpectFail(d, "", "version");
}

TEST(WeatherInfluenceCatalogue, SecondRowFaultFailsWholeFile)
{
    const std::string two = std::string(kGoodRow) + ",{\"id\":\"bad\",\"name\":\"B\",\"mode\":\"nope\"}";
    ExpectFail(OneRow(two), "bad", "mode");
}

TEST(WeatherInfluenceCatalogue, FailedReloadLeavesPreviousCatalogueIntact)
{
    InfluenceKindCatalogue cat;
    InfluenceKindError err;
    ASSERT_TRUE(cat.Load(OneRow(kGoodRow), Sidecar(), "a.json", err));
    EXPECT_FALSE(cat.Load(OneRow("{\"id\":\"x\",\"name\":\"X\",\"mode\":\"bad\"}"), Sidecar(), "b.json", err));
    EXPECT_EQ(cat.Count(), 1u);
    EXPECT_NE(cat.Find(Dia::Core::StringCRC("gale")), nullptr);
}

TEST(WeatherInfluenceCatalogue, ShippedFileLoadsStrictlyWithTheFiveGddRows)
{
    InfluenceKindCatalogue cat;
    InfluenceKindError err;
    ASSERT_TRUE(cat.Load(ShippedData(), Sidecar(), kDataRel, err)) << err.Message().AsCStr();
    ASSERT_EQ(cat.Count(), 5u);

    struct Expect { const char* id; InfluenceMode mode; float p, t, m, w; };
    const Expect expected[] = {
        { "storm",  InfluenceMode::Impulse, -0.3f, 0.0f,   0.2f,   0.0f },
        { "warmer", InfluenceMode::Sustained,  0.0f, 0.1f,   0.0f,   0.0f },
        { "cooler", InfluenceMode::Sustained,  0.0f, -0.1f,  0.0f,   0.0f },
        { "wetter", InfluenceMode::Sustained,  0.0f, 0.0f,   0.15f,  1.0f },
        { "drier",  InfluenceMode::Sustained,  0.0f, 0.0f,  -0.15f, -1.0f },
    };
    for (const Expect& e : expected)
    {
        const InfluenceKindRow* row = cat.Find(Dia::Core::StringCRC(e.id));
        ASSERT_NE(row, nullptr) << e.id;
        EXPECT_STREQ(row->idText.AsCStr(), e.id);
        EXPECT_EQ(row->mode, e.mode) << e.id;
        EXPECT_FLOAT_EQ(row->pressure, e.p) << e.id;
        EXPECT_FLOAT_EQ(row->temperature, e.t) << e.id;
        EXPECT_FLOAT_EQ(row->moisture, e.m) << e.id;
        EXPECT_FLOAT_EQ(row->water, e.w) << e.id;
        EXPECT_EQ(row->defaultFalloff, InfluenceFalloff::Smooth) << e.id;
    }
}

TEST(WeatherInfluenceCatalogue, SidecarDescribesEveryColumnWithRangeAndInRangeDefault)
{
    const Json::Value& sc = Sidecar();
    EXPECT_EQ(sc["format"].asString(), "dia.value_schema");
    EXPECT_EQ(sc["for"].asString(), "draoi.weather_influence_kinds");
    const char* const numeric[] = { "pressure", "temperature", "moisture", "water" };
    const float lo[] = { -0.5f, -0.5f, -0.5f, -2.0f };
    const float hi[] = {  0.5f,  0.5f,  0.5f,  2.0f };
    for (int i = 0; i < 4; ++i)
    {
        const std::string key = std::string("kinds[].") + numeric[i];
        const Json::Value* found = nullptr;
        for (const Json::Value& e : sc["entries"])
        {
            if (e["key"].asString() == key) { found = &e; }
        }
        ASSERT_NE(found, nullptr) << key;
        EXPECT_FLOAT_EQ(static_cast<float>((*found)["min"].asDouble()), lo[i]) << key;
        EXPECT_FLOAT_EQ(static_cast<float>((*found)["max"].asDouble()), hi[i]) << key;
        const float def = static_cast<float>((*found)["default"].asDouble());
        EXPECT_GE(def, lo[i]) << key;
        EXPECT_LE(def, hi[i]) << key;
        EXPECT_FALSE((*found)["description"].asString().empty()) << key;
    }
    for (const char* col : { "id", "name", "mode", "default_falloff" })
    {
        const std::string key = std::string("kinds[].") + col;
        bool seen = false;
        for (const Json::Value& e : sc["entries"]) { seen = seen || e["key"].asString() == key; }
        EXPECT_TRUE(seen) << key;
    }
}

TEST(WeatherInfluenceCatalogue, OmittedNumericColumnTakesSidecarDefault)
{
    Result r = LoadData(OneRow("{\"id\":\"calm\",\"name\":\"Calm\",\"mode\":\"sustained\"}"));
    ASSERT_TRUE(r.ok) << r.err.Message().AsCStr();
    const InfluenceKindRow* row = r.cat.Find(Dia::Core::StringCRC("calm"));
    ASSERT_NE(row, nullptr);
    EXPECT_FLOAT_EQ(row->pressure, 0.0f);
    EXPECT_FLOAT_EQ(row->water, 0.0f);
    EXPECT_EQ(row->defaultFalloff, InfluenceFalloff::Smooth);
}

// ---- Task 2c: reload safety (AC 54-56) -----------------------------------------------------------------------------
namespace
{
    namespace WT = Draoi::HexWorld::Weather::Testing;

    // The fixture catalogue minus the named kinds (rebuilt through the strict loader so the rows are real).
    InfluenceKindCatalogue WithoutKinds(std::initializer_list<const char*> drop)
    {
        InfluenceKindCatalogue full;
        EXPECT_TRUE(WT::BuildFixtureCatalogue(full));
        std::string rows;
        for (uint32_t i = 0; i < full.Count(); ++i)
        {
            const InfluenceKindRow& r = full.At(i);
            bool dropIt = false;
            for (const char* d : drop) { dropIt = dropIt || std::strcmp(d, r.idText.AsCStr()) == 0; }
            if (dropIt) { continue; }
            if (!rows.empty()) { rows += ","; }
            rows += "{\"id\":\"" + std::string(r.idText.AsCStr()) + "\",\"name\":\"" + std::string(r.name.AsCStr()) + "\",\"mode\":\"" +
                    (r.mode == InfluenceMode::Impulse ? "impulse" : "sustained") + "\",\"temperature\":" + std::to_string(r.temperature) + "}";
        }
        InfluenceKindCatalogue out;
        InfluenceKindError err;
        EXPECT_TRUE(out.Load(OneRow(rows), Sidecar(), "next.json", err)) << err.Message().AsCStr();
        return out;
    }
}

TEST(WeatherInfluenceCatalogue, RemovedKindStillUsedNamesTheKindAndEveryInfluenceId)
{
    InfluenceKindCatalogue current;
    ASSERT_TRUE(WT::BuildFixtureCatalogue(current));
    InfluenceBook book;
    const InfluenceRules rules = WT::DefaultTestRules();
    const InfluenceResult a = book.Add(WT::MakeCircleDesc("warmer", 10, 2), 1, rules, current, 48, true);
    const InfluenceResult b = book.Add(WT::MakeCircleDesc("storm", 12, 2), 1, rules, current, 48, true);
    const InfluenceResult c = book.Add(WT::MakeCircleDesc("warmer", 20, 2), 1, rules, current, 48, true);
    ASSERT_TRUE(a.Ok() && b.Ok() && c.Ok());
    const InfluenceKindCatalogue next = WithoutKinds({ "warmer" });
    InfluenceKindInUse use;
    ASSERT_TRUE(FindRemovedKindInUse(current, next, book, use));
    EXPECT_STREQ("warmer", use.kindText.AsCStr());
    ASSERT_EQ(2u, use.ids.Size());
    EXPECT_EQ(a.id, use.ids[0]);
    EXPECT_EQ(c.id, use.ids[1]);
}

TEST(WeatherInfluenceCatalogue, ARemovalOfAnUnusedKindOrAnAdditionOnlyReloadIsNotInUse)
{
    InfluenceKindCatalogue current;
    ASSERT_TRUE(WT::BuildFixtureCatalogue(current));
    InfluenceBook book;
    ASSERT_TRUE(book.Add(WT::MakeCircleDesc("warmer", 10, 2), 1, WT::DefaultTestRules(), current, 48, true).Ok());
    InfluenceKindInUse use;
    EXPECT_FALSE(FindRemovedKindInUse(current, WithoutKinds({ "cooler" }), book, use)) << "cooler is unused";
    InfluenceKindCatalogue smaller = WithoutKinds({ "heat_wave" });
    EXPECT_FALSE(FindRemovedKindInUse(smaller, current, book, use)) << "an addition-only reload removes nothing";
    InfluenceBook empty;
    EXPECT_FALSE(FindRemovedKindInUse(current, WithoutKinds({ "warmer" }), empty, use)) << "an empty book uses nothing";
}

TEST(WeatherInfluenceCatalogue, ASixthKindIsDataOnlyAnAddOfItFailsBeforeAndSucceedsAfter)
{
    InfluenceKindCatalogue five = WithoutKinds({ "heat_wave" });
    EXPECT_EQ(nullptr, five.Find(Dia::Core::StringCRC("heat_wave")));
    InfluenceBook book;
    const InfluenceRules rules = WT::DefaultTestRules();
    EXPECT_FALSE(book.Add(WT::MakeCircleDesc("heat_wave", 10, 2), 1, rules, five, 48, true).Ok());
    InfluenceKindCatalogue six;
    ASSERT_TRUE(WT::BuildFixtureCatalogue(six));
    EXPECT_TRUE(book.Add(WT::MakeCircleDesc("heat_wave", 10, 2), 1, rules, six, 48, true).Ok());
}

TEST(WeatherInfluenceCatalogue, LatchedEntriesCarryTheirNumbersSoACatalogueChangeDoesNotMoveThem)
{
    InfluenceKindCatalogue current;
    ASSERT_TRUE(WT::BuildFixtureCatalogue(current));
    InfluenceBook book;
    const InfluenceRules rules = WT::DefaultTestRules();
    ASSERT_TRUE(book.Add(WT::MakeCircleDesc("warmer", 20, 3, 1.0f), 1, rules, current, 48, true).Ok());
    const InfluenceSnapshot before = book.Latch();
    const InfluenceCellDelta d0 = EvaluateInfluenceCell(before, 20, 8, 6, rules);
    EXPECT_GT(d0.dTemperature, 0.0f);
    current = WithoutKinds({ "warmer" });   // the catalogue the book was fed from is replaced; the book never held it
    const InfluenceSnapshot after = book.Latch();
    const InfluenceCellDelta d1 = EvaluateInfluenceCell(after, 20, 8, 6, rules);
    EXPECT_FLOAT_EQ(d0.dTemperature, d1.dTemperature);
}

// ---------------------------------------------------------------------------------------------------------------
// Task 21: edge cases (AC 54)
// ---------------------------------------------------------------------------------------------------------------

// 255 kinds load, each Find returns its own row, and a book can use the last one.
TEST(WeatherInfluenceCatalogue, TwoHundredFiftyFiveKindsLoadAndEveryRowIsFindable)
{
    std::string rows;
    for (int i = 0; i < 255; ++i)
    {
        if (i > 0) { rows += ","; }
        rows += "{\"id\":\"kind" + std::to_string(i) + "\",\"name\":\"Kind " + std::to_string(i) +
                "\",\"mode\":\"sustained\",\"temperature\":" + std::to_string((i % 11) * 0.01) + "}";
    }
    Result r = LoadData(OneRow(rows));
    ASSERT_TRUE(r.ok) << r.err.Message().AsCStr();
    EXPECT_EQ(r.cat.Count(), 255u);
    for (int i = 0; i < 255; ++i)
    {
        const InfluenceKindRow* row = r.cat.Find(Dia::Core::StringCRC(("kind" + std::to_string(i)).c_str()));
        ASSERT_NE(row, nullptr) << i;
        EXPECT_NEAR(row->temperature, (i % 11) * 0.01f, 1e-6f) << i;
    }
    InfluenceBook book;
    const InfluenceRules rules = Testing::DefaultTestRules();
    EXPECT_TRUE(book.Add(Testing::MakeCircleDesc("kind254", 3, 1), 1, rules, r.cat, 48, true).Ok());
}

// Two kinds with the same id fail the whole file even when they are far apart, and the catalogue stays empty.
TEST(WeatherInfluenceCatalogue, TwoKindsWithTheSameIdFailTheLoadWhenFarApart)
{
    const std::string rows =
        "{\"id\":\"a\",\"name\":\"A\",\"mode\":\"sustained\"},{\"id\":\"b\",\"name\":\"B\",\"mode\":\"sustained\"},"
        "{\"id\":\"c\",\"name\":\"C\",\"mode\":\"sustained\"},{\"id\":\"a\",\"name\":\"A again\",\"mode\":\"impulse\"}";
    Result r = LoadData(OneRow(rows));
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.cat.Count(), 0u);
    EXPECT_STREQ(r.err.record.AsCStr(), "a");
}

// ---- A4 F9 row 6: preview columns --------------------------------------------------------------------------------
TEST(WeatherInfluenceCatalogue, ShippedKindsCarryTheProvisionalPreviewValues)
{
    InfluenceKindCatalogue cat;
    InfluenceKindError err;
    ASSERT_TRUE(cat.Load(ShippedData(), Sidecar(), kDataRel, err)) << err.Message().AsCStr();

    struct Expect { const char* id; float cloudAdd, precipAdd, cloudScale, tempAdd; };
    const Expect expected[] = {
        { "storm",  0.5f,  0.3f, 0.0f, 0.0f },
        { "warmer", 0.0f,  0.0f, 0.0f, 0.05f },
        { "cooler", 0.0f,  0.0f, 0.0f, -0.05f },
        { "wetter", 0.25f, 0.1f, 0.0f, 0.0f },
        { "drier",  0.0f,  0.0f, 0.5f, 0.0f },
    };
    for (const Expect& e : expected)
    {
        const InfluenceKindRow* row = cat.Find(Dia::Core::StringCRC(e.id));
        ASSERT_NE(row, nullptr) << e.id;
        EXPECT_FLOAT_EQ(row->previewCloudAdd, e.cloudAdd) << e.id;
        EXPECT_FLOAT_EQ(row->previewPrecipAdd, e.precipAdd) << e.id;
        EXPECT_FLOAT_EQ(row->previewCloudScale, e.cloudScale) << e.id;
        EXPECT_FLOAT_EQ(row->previewTempAdd, e.tempAdd) << e.id;
    }
}

TEST(WeatherInfluenceCatalogue, RowWithoutPreviewColumnsDefaultsThemToZero)
{
    Result r = LoadData(OneRow("{\"id\":\"calm\",\"name\":\"Calm\",\"mode\":\"sustained\"}"));
    ASSERT_TRUE(r.ok) << r.err.Message().AsCStr();
    const InfluenceKindRow* row = r.cat.Find(Dia::Core::StringCRC("calm"));
    ASSERT_NE(row, nullptr);
    EXPECT_FLOAT_EQ(row->previewCloudAdd, 0.0f);
    EXPECT_FLOAT_EQ(row->previewPrecipAdd, 0.0f);
    EXPECT_FLOAT_EQ(row->previewCloudScale, 0.0f);
    EXPECT_FLOAT_EQ(row->previewTempAdd, 0.0f);
}

TEST(WeatherInfluenceCatalogue, PreviewColumnsOutsideTheSidecarRangeFailNamingTheKey)
{
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"preview.cloud_scale\":5}"), "gale", "preview.cloud_scale");
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"preview.cloud_scale\":-0.1}"), "gale", "preview.cloud_scale");
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"preview.cloud_add\":1.5}"), "gale", "preview.cloud_add");
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"preview.precip_add\":-1.5}"), "gale", "preview.precip_add");
    ExpectFail(OneRow("{\"id\":\"gale\",\"name\":\"Gale\",\"mode\":\"impulse\",\"preview.temp_add\":2}"), "gale", "preview.temp_add");
}
