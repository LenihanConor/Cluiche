#include <gtest/gtest.h>

#include <string>

#include <DiaAttribute/ParameterFile.h>
#include <DiaAttribute/Testing/AttributeTestHelpers.h>
#include <Shared/Debug/ParamCommandHelper.h>

namespace CoW {
namespace Debug {
namespace Testing {

namespace {

using namespace Dia::Attribute::Testing;

class ParamCommandCurveTest : public ::testing::Test
{
protected:
    ParamCommandCurveTest() : helper(World::kWeather, file) {}
    void SetUp() override
    {
        sidecar = MakeSidecarText({
            SidecarFloat("rain.base", 0, 10, 5),
            SidecarCurve("fit.water", R"({"shape":"quadratic","exponent":2.0})"),
            SidecarCurve("fit.heat", R"({"shape":"linear"})"),
            SidecarFloat("zone", 0, 1, 0.5) }, nullptr, "test.params");
        Dia::Attribute::ParamError err;
        ASSERT_TRUE(file.Load(sidecar.c_str(), "test.params.json", nullptr, err)) << err.reason.AsCStr();
        stored = sidecar;
        helper.SetMutationEnqueue([this](const ParamMutation& m) { queue.push_back(m); return true; });
        helper.SetSidecarIO(
            [this](std::string& text, std::string& path) { text = stored; path = "test.params.json"; return true; },
            [this](const std::string& text) { stored = text; return true; });
    }
    Json::Value Call(const char* action, const char* key = nullptr)
    {
        Json::Value args(Json::objectValue);
        args["action"] = action;
        if (key != nullptr) { args["key"] = key; }
        return helper.Handle(args);
    }
    Json::Value Set(const char* key, const Json::Value& value)
    {
        Json::Value args(Json::objectValue);
        args["action"] = "set";
        args["key"] = key;
        args["value"] = value;
        return helper.Handle(args);
    }
    static Json::Value Obj(const char* text)
    {
        Json::Value v;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, v)) << text;
        return v;
    }
    void Capture()
    {
        for (const ParamMutation& m : queue) { helper.ApplyMutation(m); }
        queue.clear();
    }
    void ExpectRejected(const char* key, const Json::Value& value)
    {
        const Json::Value before = Call("get", "fit.water")["value"];
        const Json::Value r = Set(key, value);
        EXPECT_FALSE(r["success"].asBool()) << r.toStyledString();
        EXPECT_NE(std::string::npos, r["error"].asString().find(key)) << r["error"].asString();
        EXPECT_TRUE(queue.empty());
        Capture();
        EXPECT_EQ(before, Call("get", "fit.water")["value"]);
    }

    std::string sidecar;
    std::string stored;
    Dia::Attribute::ParameterFile file;
    ParamCommandHelper helper;
    std::vector<ParamMutation> queue;
};

}  // namespace

TEST_F(ParamCommandCurveTest, GetReturnsTheCurveObject)
{
    const Json::Value r = Call("get", "fit.water");
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_EQ("curve", r["kind"].asString());
    EXPECT_EQ("fit.water", r["key"].asString());
    ASSERT_TRUE(r["value"].isObject());
    EXPECT_EQ("quadratic", r["value"]["shape"].asString());
    EXPECT_DOUBLE_EQ(2.0, r["value"]["exponent"].asDouble());
    EXPECT_FALSE(r["value"]["invert"].asBool());
    EXPECT_EQ(r["value"], r["default"]);
    EXPECT_EQ("default", r["source"].asString());
}

TEST_F(ParamCommandCurveTest, GetOfAColumnKeyIsRefused)
{
    EXPECT_FALSE(Call("get", "fit.water.p")["success"].asBool());
}

TEST_F(ParamCommandCurveTest, ListShowsOneRowPerCurveAndNoColumnRows)
{
    const Json::Value r = Call("list");
    ASSERT_TRUE(r["success"].asBool());
    ASSERT_EQ(4u, r["params"].size());
    int curves = 0;
    for (const Json::Value& row : r["params"])
    {
        const std::string key = row["key"].asString();
        EXPECT_TRUE(key.size() < 2 || key.compare(key.size() - 2, 2, ".p") != 0) << key;
        EXPECT_TRUE(key.size() < 2 || key.compare(key.size() - 2, 2, ".w") != 0) << key;
        EXPECT_EQ(std::string::npos, key.find("shape")) << key;
        EXPECT_EQ(std::string::npos, key.find("invert")) << key;
        if (row["kind"].asString() == "curve") { ++curves; EXPECT_TRUE(row["value"].isObject()); }
    }
    EXPECT_EQ(2, curves);
    EXPECT_EQ("rain.base", r["params"][0u]["key"].asString());
    EXPECT_EQ("zone", r["params"][3u]["key"].asString());
}

TEST_F(ParamCommandCurveTest, ListPrefixSelectsCurves)
{
    const Json::Value r = Call("list");
    Json::Value args(Json::objectValue);
    args["action"] = "list";
    args["prefix"] = "fit.";
    const Json::Value filtered = helper.Handle(args);
    ASSERT_EQ(2u, filtered["params"].size());
    EXPECT_EQ(4u, r["params"].size());
}

TEST_F(ParamCommandCurveTest, SetValidObjectUpdatesAfterCapture)
{
    const Json::Value r = Set("fit.water", Obj(R"({"shape":"bell","centre":0.3,"invert":true})"));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["queued"].asBool());
    EXPECT_EQ("quadratic", Call("get", "fit.water")["value"]["shape"].asString());   // not applied until Capture
    Capture();
    const Json::Value g = Call("get", "fit.water");
    EXPECT_EQ("bell", g["value"]["shape"].asString());
    EXPECT_DOUBLE_EQ(0.3, g["value"]["centre"].asDouble());
    EXPECT_TRUE(g["value"]["invert"].asBool());
    EXPECT_EQ("set", g["source"].asString());
    EXPECT_EQ("quadratic", g["default"]["shape"].asString());
    EXPECT_EQ("default", Call("get", "fit.heat")["source"].asString());
}

TEST_F(ParamCommandCurveTest, SetRejectsUnknownShape)
{
    ExpectRejected("fit.water", Obj(R"({"shape":"zigzag"})"));
}

TEST_F(ParamCommandCurveTest, SetRejectsMemberForTheWrongShape)
{
    ExpectRejected("fit.water", Obj(R"({"shape":"linear","exponent":2.0})"));
}

TEST_F(ParamCommandCurveTest, SetRejectsOutOfRange)
{
    ExpectRejected("fit.water", Obj(R"({"shape":"bell","centre":9.0})"));
}

TEST_F(ParamCommandCurveTest, SetRejectsNonObject)
{
    ExpectRejected("fit.water", Json::Value(2.0));
    ExpectRejected("fit.water", Json::Value("bell"));
}

TEST_F(ParamCommandCurveTest, SetRejectsAColumnKey)
{
    ExpectRejected("fit.water.p", Obj(R"({"shape":"linear"})"));
    ExpectRejected("fit.water.p", Json::Value(3.0));
}

TEST_F(ParamCommandCurveTest, MixedFileFloatSetStillWorks)
{
    ASSERT_TRUE(Set("rain.base", Json::Value(7.5))["success"].asBool());
    ASSERT_TRUE(Set("fit.heat", Obj(R"({"shape":"linear","invert":true})"))["success"].asBool());
    Capture();
    EXPECT_DOUBLE_EQ(7.5, Call("get", "rain.base")["value"].asDouble());
    EXPECT_TRUE(Call("get", "fit.heat")["value"]["invert"].asBool());
}

TEST_F(ParamCommandCurveTest, SaveDefaultsRewritesTheCurveDefaultAndItReloads)
{
    ASSERT_TRUE(Set("fit.water", Obj(R"({"shape":"bell","centre":0.3,"invert":true})"))["success"].asBool());
    ASSERT_TRUE(Set("rain.base", Json::Value(7.5))["success"].asBool());
    Capture();
    const Json::Value saved = Call("save_defaults");
    ASSERT_TRUE(saved["success"].asBool()) << saved.toStyledString();
    ASSERT_EQ(2u, saved["changed"].size());
    EXPECT_NE(sidecar, stored);

    Dia::Attribute::ParameterFile reloaded;
    Dia::Attribute::ParamError err;
    ASSERT_TRUE(reloaded.Load(stored.c_str(), "test.params.json", nullptr, err)) << err.reason.AsCStr();
    Dia::Maths::ResponseCurve a;
    Dia::Maths::ResponseCurve b;
    ASSERT_TRUE(file.GetCurve(Dia::Core::StringCRC("fit.water"), a));
    ASSERT_TRUE(reloaded.GetCurve(Dia::Core::StringCRC("fit.water"), b));
    EXPECT_EQ(Dia::Attribute::ParameterFile::CurveToJson(a), Dia::Attribute::ParameterFile::CurveToJson(b));
    EXPECT_EQ("bell", Dia::Attribute::ParameterFile::CurveToJson(b)["shape"].asString());
    EXPECT_EQ(file.Hash(), reloaded.Hash());
}

TEST_F(ParamCommandCurveTest, SaveDefaultsWithUnchangedCurvesListsNothing)
{
    const Json::Value saved = Call("save_defaults");
    ASSERT_TRUE(saved["success"].asBool());
    EXPECT_EQ(0u, saved["changed"].size());
    EXPECT_EQ(sidecar, stored);
}

}  // namespace Testing
}  // namespace Debug
}  // namespace CoW
