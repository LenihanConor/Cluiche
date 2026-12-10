// WeatherTestbed card section (plan row 18, ACs 23-24): control translation posts exactly the model's commands, the card
// source includes no module header, the stats are shown read-only, the section is registered by the section set.
#include "World/WorldGen/WorldGenerationModule.h"
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include "Testbeds/WeatherTestbed/WeatherTestbedCardSection.h"
#include "Testbeds/WeatherTestbed/WeatherTestbedCard.h"
#include "Debug/DebugSections/CowDebugSectionSet.h"
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>

#include <fstream>
#include <sstream>

using Dia::Core::StringCRC;
using namespace CoW;

namespace {

struct Recorder
{
    std::vector<WeatherTestbedCardCommand> posted;
    bool ok = true;
    WeatherTestbedCardSection::Poster Poster()
    {
        return [this](const WeatherTestbedCardCommand& c, std::string* err) {
            posted.push_back(c);
            if (!ok && err) { *err = "refused"; }
            return ok;
        };
    }
};

WeatherTestbedCardStats ReadyStats(WeatherTestbedStepMode mode)
{
    WeatherTestbedBundleStatus b;
    b.bundleId = "coast_range"; b.size = "Small"; b.terrainHash = 0xABCDEFull; b.revision = 4;
    return WeatherTestbedCardModel::Make(b, mode, WeatherTestbedHealthInput{});
}

bool SameCommands(const std::vector<WeatherTestbedCardCommand>& a, const std::vector<WeatherTestbedCardCommand>& b)
{
    if (a.size() != b.size()) { return false; }
    for (size_t i = 0; i < a.size(); ++i)
    {
        if (a[i].target != b[i].target || a[i].domain != b[i].domain || a[i].name != b[i].name || !(a[i].args == b[i].args)) { return false; }
    }
    return true;
}

std::string ReadFile(const std::string& path)
{
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string CardSourceDir()
{
    std::string p = __FILE__;
    for (char& c : p) { if (c == '\\') { c = '/'; } }
    const size_t i = p.rfind("/Tests/Weather/");
    return p.substr(0, i) + "/Testbeds/WeatherTestbed/";
}

} // namespace

TEST(WeatherTestbedCardSection, ModeSwitchPostsExactlyTheModelCommands)
{
    for (const char* mode : { "sync", "deferred" })
    {
        Recorder r;
        WeatherTestbedCardSection s([] { return ReadyStats(WeatherTestbedStepMode::kSync); }, r.Poster());
        Json::Value args(Json::objectValue); args["mode"] = mode;
        s.OnCommand(StringCRC("set_mode"), args);
        const WeatherTestbedStepMode m = std::string(mode) == "sync" ? WeatherTestbedStepMode::kSync : WeatherTestbedStepMode::kDeferred;
        EXPECT_TRUE(SameCommands(r.posted, WeatherTestbedCardModel::ModeSwitchCommands(m))) << mode;
    }
}

TEST(WeatherTestbedCardSection, StepOneWeekPostsModelCommandsForCurrentMode)
{
    for (WeatherTestbedStepMode mode : { WeatherTestbedStepMode::kSync, WeatherTestbedStepMode::kDeferred })
    {
        Recorder r;
        WeatherTestbedCardSection s([mode] { return ReadyStats(mode); }, r.Poster());
        s.OnCommand(StringCRC("step_one_week"), Json::Value());
        EXPECT_TRUE(SameCommands(r.posted, WeatherTestbedCardModel::StepOneWeekCommands(mode)));
    }
}

TEST(WeatherTestbedCardSection, StepOneWeekRefusedWithNoReadyBundle)
{
    Recorder r;
    WeatherTestbedCardSection s([] { return WeatherTestbedCardModel::Make(WeatherTestbedBundleStatus{}, WeatherTestbedStepMode::kSync, WeatherTestbedHealthInput{}); }, r.Poster());
    s.OnCommand(StringCRC("step_one_week"), Json::Value());
    EXPECT_TRUE(r.posted.empty());
}

TEST(WeatherTestbedCardSection, BoundarySwitchPostsModelCommandForBothValues)
{
    for (bool on : { true, false })
    {
        Recorder r;
        WeatherTestbedCardSection s([] { return ReadyStats(WeatherTestbedStepMode::kSync); }, r.Poster());
        Json::Value args(Json::objectValue); args["edge_inflow"] = on;
        s.OnCommand(StringCRC("set_boundary"), args);
        EXPECT_TRUE(SameCommands(r.posted, WeatherTestbedCardModel::BoundarySwitchCommands(on)));
    }
}

TEST(WeatherTestbedCardSection, BadArgsAndUnknownCommandsPostNothing)
{
    Recorder r;
    WeatherTestbedCardSection s([] { return ReadyStats(WeatherTestbedStepMode::kSync); }, r.Poster());
    Json::Value bad(Json::objectValue); bad["mode"] = "warp";
    s.OnCommand(StringCRC("set_mode"), bad);
    s.OnCommand(StringCRC("set_boundary"), Json::Value(Json::objectValue));
    s.OnCommand(StringCRC("nope"), Json::Value());
    EXPECT_TRUE(r.posted.empty());
}

TEST(WeatherTestbedCardSection, FailedPostStopsTheHandOff)
{
    Recorder r; r.ok = false;
    WeatherTestbedCardSection s([] { return ReadyStats(WeatherTestbedStepMode::kSync); }, r.Poster());
    s.OnCommand(StringCRC("step_one_week"), Json::Value());
    EXPECT_EQ(r.posted.size(), 1u);   // Sync lists two commands; the first failure stops the rest
}

TEST(WeatherTestbedCardSection, StateShowsReadOnlyStatsAndFailingCause)
{
    WeatherTestbedCardStats st = ReadyStats(WeatherTestbedStepMode::kDeferred);
    st.healthStatus = Dia::Observation::Health::HealthStatus::kFailing;
    st.healthCause = "weather stage broke";
    WeatherTestbedCardSection s([st] { return st; }, {});
    Json::Value out;
    s.GetJSONState(out);
    EXPECT_EQ(out["bundle_id"].asString(), "coast_range");
    EXPECT_EQ(out["size"].asString(), "Small");
    EXPECT_EQ(out["terrain_hash"].asString(), "0000000000abcdef");
    EXPECT_EQ(out["revision"].asUInt(), 4u);
    EXPECT_EQ(out["step_mode"].asString(), "deferred");
    EXPECT_EQ(out["baseline_note"].asString(), "table baseline (no ecology), expected");
    EXPECT_EQ(out["health"].asString(), "failing");
    EXPECT_EQ(out["health_cause"].asString(), "weather stage broke");
    ASSERT_EQ(out["controls"].size(), 3u);
}

TEST(WeatherTestbedCardSection, NoStatsSourceIsUnavailable)
{
    WeatherTestbedCardSection s({}, {});
    Json::Value out;
    s.GetJSONState(out);
    EXPECT_FALSE(out["available"].asBool());
}

TEST(WeatherTestbedCardSection, SourceIncludesNoModuleHeaderBesidesTheStatsModel)
{
    for (const char* file : { "WeatherTestbedCardSection.h", "WeatherTestbedCardSection.cpp" })
    {
        const std::string text = ReadFile(CardSourceDir() + file);
        ASSERT_FALSE(text.empty()) << file;
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line))
        {
            if (line.find("#include") == std::string::npos) { continue; }
            EXPECT_EQ(line.find("Module.h"), std::string::npos) << file << ": " << line;
            EXPECT_EQ(line.find("Module/"), std::string::npos) << file << ": " << line;
            EXPECT_EQ(line.find("/World/"), std::string::npos) << file << ": " << line;
            EXPECT_EQ(line.find("<World/"), std::string::npos) << file << ": " << line;
        }
    }
}

TEST(WeatherTestbedCardSection, DescriptionFitsAndDescriptorUsesComplete)
{
    EXPECT_LE(std::string(WeatherTestbedCard::kDescription).size(), 80u);
    EXPECT_EQ(WeatherTestbedCard::MakeDescriptor().uses.size(), 4u);
}

TEST(WeatherTestbedCardSection, SectionSetRegistersItOnlyWhenTheTestbedIsPresent)
{
    Dia::VisualDebugger::DebugSectionRegistry reg;
    {
        DebugSections::CowDebugSectionSet set;
        DebugSections::CowDebugSectionSet::Owners owners;
        owners.testbedStats = [] { return ReadyStats(WeatherTestbedStepMode::kSync); };
        set.Start(reg, {}, owners);
        EXPECT_NE(reg.Find(StringCRC(WeatherTestbedCardSection::kId)), nullptr);
        set.Stop();
        EXPECT_EQ(reg.Find(StringCRC(WeatherTestbedCardSection::kId)), nullptr);
    }
    DebugSections::CowDebugSectionSet bare;
    bare.Start(reg, {}, DebugSections::CowDebugSectionSet::Owners{});
    EXPECT_EQ(reg.Find(StringCRC(WeatherTestbedCardSection::kId)), nullptr);
    bare.Stop();
}

#endif // DIA_DEBUG
