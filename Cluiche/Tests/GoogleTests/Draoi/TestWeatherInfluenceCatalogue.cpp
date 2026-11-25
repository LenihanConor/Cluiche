#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>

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
        return Parse("{\"format\":\"cow.weather_influence_kinds\",\"version\":1,\"kinds\":[" + rowBody + "]}");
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
    EXPECT_EQ(sc["for"].asString(), "cow.weather_influence_kinds");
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
