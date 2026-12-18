// Hydrology F3 Task 21: HydrologyModule config (AC 2: config errors name the key; defaults). The stage-side effects
// (spin-up weeks, start coldness, the config fixed driver built at world ingest) are checked through the module's accessors.
// The manifest half of AC 1 is the HydrologyManifest fixtures (Dia/DiaCLI/tests/test_validate_hydrology_manifest.py).
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <gtest/gtest.h>
#include <string>

namespace
{
using Dia::Core::StringCRC;

class ConfigProbe : public CoW::HydrologyModule
{
public:
    explicit ConfigProbe(const StringCRC& id) : CoW::HydrologyModule(id) {}
    void CallConfigure(const char* json) { OnConfigure(json); }
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
};
}

TEST(HydrologyConfigDefaults, OmittedConfigGivesSpinUp52AndColdnessZero)
{
    for (const char* json : { "", "{}" })
    {
        ConfigProbe m(StringCRC("HydrologyModule"));
        m.CallConfigure(json);
        EXPECT_TRUE(m.ConfigOk()) << json;
        EXPECT_EQ(52u, m.ConfiguredSpinUpWeeks()) << json;
        EXPECT_EQ(52u, m.GetStage().SpinUpWeeks()) << json;
        EXPECT_EQ(0.0f, m.ConfiguredStartColdness()) << json;
        EXPECT_FALSE(m.HasConfiguredFixedInput()) << json;
        EXPECT_EQ("json.hydro_params_schema", m.ConfiguredSidecarRef()) << json;
    }
}

TEST(HydrologyConfigParse, AcceptsAFullBlock)
{
    ConfigProbe m(StringCRC("HydrologyModule"));
    m.CallConfigure(R"({"parameters":"json.my_sidecar","packs":[{"a":1},"json.pack"],"spinup_weeks":104,"start_coldness":0.25,
        "fixed_input":{"mode":"constant","water_to_ground":0.4,"temperature":0.6}})");
    EXPECT_TRUE(m.ConfigOk()) << m.ConfigErrorKey() << ": " << m.ConfigErrorReason();
    EXPECT_EQ("json.my_sidecar", m.ConfiguredSidecarRef());
    EXPECT_EQ(2u, m.ConfiguredPackCount());
    EXPECT_EQ(104u, m.ConfiguredSpinUpWeeks());
    EXPECT_EQ(104u, m.GetStage().SpinUpWeeks());
    EXPECT_FLOAT_EQ(0.25f, m.ConfiguredStartColdness());
    EXPECT_TRUE(m.HasConfiguredFixedInput());
}

TEST(HydrologyConfigParse, SpinUpWeeksAcceptsTheWholeRange)
{
    const struct { const char* json; uint32_t weeks; } cases[] = {
        { "{\"spinup_weeks\":0}", 0 }, { "{\"spinup_weeks\":1}", 1 }, { "{\"spinup_weeks\":520}", 520 }, { "{\"spinup_weeks\":13.0}", 13 } };
    for (const auto& c : cases)
    {
        ConfigProbe m(StringCRC("HydrologyModule"));
        m.CallConfigure(c.json);
        EXPECT_TRUE(m.ConfigOk()) << c.json;
        EXPECT_EQ(c.weeks, m.ConfiguredSpinUpWeeks()) << c.json;
    }
}

TEST(HydrologyConfigErrors, SpinUpWeeksOutOfRangeOrNonIntegerNamesTheKey)
{
    for (const char* json : { "{\"spinup_weeks\":-1}", "{\"spinup_weeks\":521}", "{\"spinup_weeks\":52.5}", "{\"spinup_weeks\":\"52\"}",
                              "{\"spinup_weeks\":null}", "{\"spinup_weeks\":true}", "{\"spinup_weeks\":[52]}" })
    {
        ConfigProbe m(StringCRC("HydrologyModule"));
        m.CallConfigure(json);
        EXPECT_FALSE(m.ConfigOk()) << json;
        EXPECT_EQ("spinup_weeks", m.ConfigErrorKey()) << json;
        EXPECT_FALSE(m.ConfigErrorReason().empty()) << json;
    }
}

TEST(HydrologyConfigErrors, StartColdnessOutOfRangeOrWrongTypeNamesTheKey)
{
    for (const char* json : { "{\"start_coldness\":-0.1}", "{\"start_coldness\":1.5}", "{\"start_coldness\":\"0\"}", "{\"start_coldness\":null}" })
    {
        ConfigProbe m(StringCRC("HydrologyModule"));
        m.CallConfigure(json);
        EXPECT_FALSE(m.ConfigOk()) << json;
        EXPECT_EQ("start_coldness", m.ConfigErrorKey()) << json;
    }
    for (const char* json : { "{\"start_coldness\":0}", "{\"start_coldness\":1}", "{\"start_coldness\":0.5}" })
    {
        ConfigProbe m(StringCRC("HydrologyModule"));
        m.CallConfigure(json);
        EXPECT_TRUE(m.ConfigOk()) << json;
    }
}

TEST(HydrologyConfigErrors, FixedInputProblemsNameTheKey)
{
    const struct { const char* json; const char* key; } cases[] = {
        { R"({"fixed_input":5})", "fixed_input" },
        { R"({"fixed_input":{}})", "fixed_input.mode" },
        { R"({"fixed_input":{"mode":"ramp"}})", "fixed_input.mode" },
        { R"({"fixed_input":{"mode":"constant","temperature":0.5}})", "fixed_input.water_to_ground" },
        { R"({"fixed_input":{"mode":"constant","water_to_ground":1.0}})", "fixed_input.temperature" },
        { R"({"fixed_input":{"mode":"constant","water_to_ground":-1.0,"temperature":0.5}})", "fixed_input.water_to_ground" },
        { R"({"fixed_input":{"mode":"constant","water_to_ground":1.0,"temperature":1.5}})", "fixed_input.temperature" },
        { R"({"fixed_input":{"mode":"script","water_to_ground":[1,2],"temperature":[0.5]}})", "fixed_input" },
        { R"({"fixed_input":{"mode":"script","water_to_ground":[],"temperature":[]}})", "fixed_input.water_to_ground" },
        { R"({"fixed_input":{"mode":"script","water_to_ground":[1,-2],"temperature":[0.5,0.5]}})", "fixed_input" },
        { R"({"fixed_input":{"mode":"script","water_to_ground":[1,2],"temperature":[0.5,2.0]}})", "fixed_input" },
        { R"({"fixed_input":{"mode":"script","water_to_ground":[1,"x"],"temperature":[0.5,0.5]}})", "fixed_input.water_to_ground" },
    };
    for (const auto& c : cases)
    {
        ConfigProbe m(StringCRC("HydrologyModule"));
        m.CallConfigure(c.json);
        EXPECT_FALSE(m.ConfigOk()) << c.json;
        EXPECT_EQ(c.key, m.ConfigErrorKey()) << c.json;
        EXPECT_FALSE(m.HasConfiguredFixedInput()) << c.json;
    }
}

TEST(HydrologyConfigParse, FixedInputScriptAndConstantAreAccepted)
{
    for (const char* json : { R"({"fixed_input":{"mode":"constant","water_to_ground":0,"temperature":0}})",
                              R"({"fixed_input":{"mode":"script","water_to_ground":[0,1,2],"temperature":[0,0.5,1]}})" })
    {
        ConfigProbe m(StringCRC("HydrologyModule"));
        m.CallConfigure(json);
        EXPECT_TRUE(m.ConfigOk()) << json << " " << m.ConfigErrorKey();
        EXPECT_TRUE(m.HasConfiguredFixedInput()) << json;
    }
}

TEST(HydrologyConfigErrors, MalformedOrWrongTypedKeysNameTheKey)
{
    const struct { const char* json; const char* key; } cases[] = {
        { "[1,2]", "config" }, { "{bad", "config" }, { R"({"parameters":5})", "parameters" }, { R"({"parameters":""})", "parameters" },
        { R"({"packs":"a"})", "packs" }, { R"({"packs":[5]})", "packs" }, { R"({"packs":[""]})", "packs" } };
    for (const auto& c : cases)
    {
        ConfigProbe m(StringCRC("HydrologyModule"));
        m.CallConfigure(c.json);
        EXPECT_FALSE(m.ConfigOk()) << c.json;
        EXPECT_EQ(c.key, m.ConfigErrorKey()) << c.json;
    }
}

TEST(HydrologyConfigErrors, AConfigErrorStopsTheModuleStarting)
{
    ConfigProbe m(StringCRC("HydrologyModule"));
    m.CallConfigure("{\"spinup_weeks\":9999}");
    EXPECT_EQ(Dia::ApplicationFlow::StartResult::kFailed, m.CallStart());
}

TEST(HydrologyConfigParse, ReconfigureResetsToDefaults)
{
    ConfigProbe m(StringCRC("HydrologyModule"));
    m.CallConfigure(R"({"spinup_weeks":7,"start_coldness":0.5,"fixed_input":{"mode":"constant","water_to_ground":1,"temperature":0.5}})");
    m.CallConfigure("{}");
    EXPECT_TRUE(m.ConfigOk());
    EXPECT_EQ(52u, m.ConfiguredSpinUpWeeks());
    EXPECT_EQ(0.0f, m.ConfiguredStartColdness());
    EXPECT_FALSE(m.HasConfiguredFixedInput());
}
