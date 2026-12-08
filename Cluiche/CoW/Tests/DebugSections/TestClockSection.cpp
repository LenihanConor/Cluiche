// ClockSection: data-to-JSON mapping per row, command routing, edge cases (stub source, no Application).
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <Modules/DebugSections/ClockSection.h>

#include <vector>

using namespace CoW::DebugSections;
using CoW::PauseSource;
using CoW::SpeedTier;
using Dia::Core::StringCRC;

namespace {

struct Stub
{
    ClockSnapshot snap;
    ClockStepMode mode = ClockStepMode::kSync;
    bool accept = true;
    std::vector<SpeedTier> speeds;
    std::vector<ClockStepUnit> steps;
    std::vector<bool> modes;

    ClockSource Make()
    {
        ClockSource s;
        s.read = [this]() { return snap; };
        s.readMode = [this]() { return mode; };
        s.requestSpeed = [this](SpeedTier t) { speeds.push_back(t); return accept; };
        s.step = [this](ClockStepUnit u) { steps.push_back(u); return accept; };
        s.setDeferred = [this](bool d) { modes.push_back(d); return accept; };
        return s;
    }
};

Json::Value Args(const char* json)
{
    Json::Value v;
    Json::Reader reader;
    EXPECT_TRUE(reader.parse(json, v));
    return v;
}

Json::Value State(ClockSection& section)
{
    Json::Value out;
    section.GetJSONState(out);
    return out;
}

} // namespace

TEST(ClockSection, IdAndDisplayName)
{
    ClockSection section{ClockSource{}};
    EXPECT_EQ(section.GetId(), StringCRC("clock"));
    EXPECT_STREQ(section.GetDisplayName(), "Clock");
}

TEST(ClockSection, DayZeroRows)
{
    Stub stub;
    ClockSection section(stub.Make());
    const Json::Value out = State(section);
    EXPECT_TRUE(out["available"].asBool());
    EXPECT_EQ(out["date"].asString(), "Year 1, Season 1, Week 1, Day 1");
    EXPECT_EQ(out["day"].asUInt64(), 0u);
    EXPECT_EQ(out["dayOfWeek"].asUInt64(), 0u);
    EXPECT_EQ(out["week"].asUInt64(), 0u);
    EXPECT_EQ(out["season"].asUInt64(), 0u);
    EXPECT_EQ(out["year"].asUInt64(), 0u);
}

TEST(ClockSection, CalendarRowsForMidYearDay)
{
    Stub stub;
    // Year 2 (364 days), season index 2 (2*91), week index 3 (3*7), day-of-week 4.
    stub.snap.day = CoW::kDaysPerYear + 2 * CoW::kDaysPerSeason + 3 * CoW::kDaysPerWeek + 4;
    ClockSection section(stub.Make());
    const Json::Value out = State(section);
    EXPECT_EQ(out["year"].asUInt64(), 1u);
    EXPECT_EQ(out["season"].asUInt64(), 2u);
    EXPECT_EQ(out["week"].asUInt64(), 3u);
    EXPECT_EQ(out["dayOfWeek"].asUInt64(), 4u);
    EXPECT_EQ(out["day"].asUInt64(), stub.snap.day);
    EXPECT_EQ(out["date"].asString(), "Year 2, Season 3, Week 4, Day 5");
}

TEST(ClockSection, SeasonAndWeekWrapAtBoundaries)
{
    Stub stub;
    stub.snap.day = CoW::kDaysPerYear - 1;   // last day of year 0
    ClockSection section(stub.Make());
    Json::Value out = State(section);
    EXPECT_EQ(out["year"].asUInt64(), 0u);
    EXPECT_EQ(out["season"].asUInt64(), CoW::kSeasonsPerYear - 1);
    EXPECT_EQ(out["week"].asUInt64(), CoW::kWeeksPerSeason - 1);
    EXPECT_EQ(out["dayOfWeek"].asUInt64(), CoW::kDaysPerWeek - 1);

    stub.snap.day = CoW::kDaysPerYear;       // first day of year 1
    out = State(section);
    EXPECT_EQ(out["year"].asUInt64(), 1u);
    EXPECT_EQ(out["season"].asUInt64(), 0u);
    EXPECT_EQ(out["week"].asUInt64(), 0u);
}

TEST(ClockSection, PausedRowsPerSource)
{
    Stub stub;
    stub.snap.paused = true;
    stub.snap.speedTier = SpeedTier::Paused;
    stub.snap.pauseSource = PauseSource::Player;
    ClockSection section(stub.Make());
    Json::Value out = State(section);
    EXPECT_TRUE(out["paused"].asBool());
    EXPECT_EQ(out["pauseSource"].asString(), "player");
    EXPECT_EQ(out["speed"].asString(), "Paused");
    EXPECT_EQ(out["speedTier"].asInt(), 0);
    EXPECT_FLOAT_EQ(out["timeScale"].asFloat(), 0.0f);

    stub.snap.pauseSource = PauseSource::Modal;
    EXPECT_EQ(State(section)["pauseSource"].asString(), "modal");
}

TEST(ClockSection, RunningRows)
{
    Stub stub;
    stub.snap.paused = false;
    stub.snap.speedTier = SpeedTier::Fast;
    stub.snap.pauseSource = PauseSource::None;
    stub.snap.timeScale = 0.1f;
    ClockSection section(stub.Make());
    const Json::Value out = State(section);
    EXPECT_FALSE(out["paused"].asBool());
    EXPECT_EQ(out["pauseSource"].asString(), "none");
    EXPECT_EQ(out["speed"].asString(), "Fast");
    EXPECT_EQ(out["speedTier"].asInt(), 3);
    EXPECT_FLOAT_EQ(out["timeScale"].asFloat(), 0.1f);
}

TEST(ClockSection, ModeRowPerState)
{
    Stub stub;
    ClockSection section(stub.Make());
    stub.mode = ClockStepMode::kSync;
    EXPECT_EQ(State(section)["mode"].asString(), "sync");
    stub.mode = ClockStepMode::kDeferred;
    EXPECT_EQ(State(section)["mode"].asString(), "deferred");
    stub.mode = ClockStepMode::kUnavailable;
    EXPECT_EQ(State(section)["mode"].asString(), "unavailable");
}

TEST(ClockSection, MissingModeSourceReadsUnavailable)
{
    Stub stub;
    ClockSource source = stub.Make();
    source.readMode = nullptr;
    ClockSection section(std::move(source));
    const Json::Value out = State(section);
    EXPECT_EQ(out["mode"].asString(), "unavailable");
    EXPECT_TRUE(out["available"].asBool());
}

TEST(ClockSection, EmptySourceIsUnavailableAndSafe)
{
    ClockSection section{ClockSource{}};
    Json::Value out;
    out["stale"] = 1;
    section.GetJSONState(out);
    EXPECT_FALSE(out["available"].asBool());
    EXPECT_FALSE(out.isMember("stale"));
    EXPECT_FALSE(out.isMember("day"));
    section.OnCommand(StringCRC("pause"), Json::Value());
    section.OnCommand(StringCRC("speed"), Args("{\"value\":2}"));
    section.OnCommand(StringCRC("step"), Json::Value());
    section.OnCommand(StringCRC("mode"), Args("{\"mode\":\"sync\"}"));
}

TEST(ClockSection, GetJSONStateReplacesPreviousContent)
{
    Stub stub;
    ClockSection section(stub.Make());
    Json::Value out;
    out["leftover"] = true;
    section.GetJSONState(out);
    EXPECT_FALSE(out.isMember("leftover"));
}

TEST(ClockSection, PauseCommandRequestsPaused)
{
    Stub stub;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("pause"), Json::Value());
    ASSERT_EQ(stub.speeds.size(), 1u);
    EXPECT_EQ(stub.speeds[0], SpeedTier::Paused);
    EXPECT_TRUE(stub.steps.empty());
}

TEST(ClockSection, SpeedCommandRoutesEveryTier)
{
    Stub stub;
    ClockSection section(stub.Make());
    for (int tier = 0; tier <= 4; ++tier)
    {
        Json::Value args(Json::objectValue);
        args["value"] = tier;
        section.OnCommand(StringCRC("speed"), args);
    }
    ASSERT_EQ(stub.speeds.size(), 5u);
    for (int tier = 0; tier <= 4; ++tier)
        EXPECT_EQ(stub.speeds[tier], static_cast<SpeedTier>(tier));
}

TEST(ClockSection, SpeedCommandRoundsFractionalValue)
{
    Stub stub;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("speed"), Args("{\"value\":2.6}"));
    ASSERT_EQ(stub.speeds.size(), 1u);
    EXPECT_EQ(stub.speeds[0], SpeedTier::Fast);
}

TEST(ClockSection, SpeedCommandRejectsBadArgs)
{
    Stub stub;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("speed"), Json::Value());
    section.OnCommand(StringCRC("speed"), Args("{}"));
    section.OnCommand(StringCRC("speed"), Args("{\"value\":\"2\"}"));
    section.OnCommand(StringCRC("speed"), Args("{\"value\":-1}"));
    section.OnCommand(StringCRC("speed"), Args("{\"value\":5}"));
    section.OnCommand(StringCRC("speed"), Args("{\"value\":null}"));
    EXPECT_TRUE(stub.speeds.empty());
}

TEST(ClockSection, StepDefaultsToDay)
{
    Stub stub;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("step"), Json::Value());
    section.OnCommand(StringCRC("step"), Args("{}"));
    ASSERT_EQ(stub.steps.size(), 2u);
    EXPECT_EQ(stub.steps[0], ClockStepUnit::Day);
    EXPECT_EQ(stub.steps[1], ClockStepUnit::Day);
    EXPECT_TRUE(stub.speeds.empty());
}

TEST(ClockSection, StepRoutesEachUnit)
{
    Stub stub;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("step"), Args("{\"unit\":\"day\"}"));
    section.OnCommand(StringCRC("step"), Args("{\"unit\":\"week\"}"));
    section.OnCommand(StringCRC("step"), Args("{\"unit\":\"season\"}"));
    section.OnCommand(StringCRC("step"), Args("{\"unit\":\"year\"}"));
    ASSERT_EQ(stub.steps.size(), 4u);
    EXPECT_EQ(stub.steps[0], ClockStepUnit::Day);
    EXPECT_EQ(stub.steps[1], ClockStepUnit::Week);
    EXPECT_EQ(stub.steps[2], ClockStepUnit::Season);
    EXPECT_EQ(stub.steps[3], ClockStepUnit::Year);
}

TEST(ClockSection, StepRejectsUnknownOrNonStringUnit)
{
    Stub stub;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("step"), Args("{\"unit\":\"decade\"}"));
    section.OnCommand(StringCRC("step"), Args("{\"unit\":\"Week\"}"));
    section.OnCommand(StringCRC("step"), Args("{\"unit\":3}"));
    EXPECT_TRUE(stub.steps.empty());
}

TEST(ClockSection, RefusedCommandsDoNotThrowOrCascade)
{
    Stub stub;
    stub.accept = false;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("pause"), Json::Value());
    section.OnCommand(StringCRC("speed"), Args("{\"value\":1}"));
    section.OnCommand(StringCRC("step"), Json::Value());
    section.OnCommand(StringCRC("mode"), Args("{\"mode\":\"deferred\"}"));
    EXPECT_EQ(stub.speeds.size(), 2u);
    EXPECT_EQ(stub.steps.size(), 1u);
    EXPECT_EQ(stub.modes.size(), 1u);
}

TEST(ClockSection, MissingStepFunctionIsNoOp)
{
    Stub stub;
    ClockSource source = stub.Make();
    source.step = nullptr;
    ClockSection section(std::move(source));
    section.OnCommand(StringCRC("step"), Args("{\"unit\":\"week\"}"));
    EXPECT_TRUE(stub.steps.empty());
}

TEST(ClockSection, ModeCommandRoutes)
{
    Stub stub;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("mode"), Args("{\"mode\":\"deferred\"}"));
    section.OnCommand(StringCRC("mode"), Args("{\"mode\":\"sync\"}"));
    ASSERT_EQ(stub.modes.size(), 2u);
    EXPECT_TRUE(stub.modes[0]);
    EXPECT_FALSE(stub.modes[1]);
}

TEST(ClockSection, ModeCommandRejectsBadArgs)
{
    Stub stub;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("mode"), Json::Value());
    section.OnCommand(StringCRC("mode"), Args("{}"));
    section.OnCommand(StringCRC("mode"), Args("{\"mode\":\"async\"}"));
    section.OnCommand(StringCRC("mode"), Args("{\"mode\":true}"));
    EXPECT_TRUE(stub.modes.empty());
}

TEST(ClockSection, UnknownCommandReachesNoOwner)
{
    Stub stub;
    ClockSection section(stub.Make());
    section.OnCommand(StringCRC("setScale"), Args("{\"key\":\"speed\",\"value\":2}"));
    section.OnCommand(StringCRC("nonsense"), Json::Value());
    EXPECT_TRUE(stub.speeds.empty());
    EXPECT_TRUE(stub.steps.empty());
    EXPECT_TRUE(stub.modes.empty());
}

TEST(ClockSection, StepUnitNames)
{
    EXPECT_STREQ(ClockStepUnitName(ClockStepUnit::Day), "day");
    EXPECT_STREQ(ClockStepUnitName(ClockStepUnit::Week), "week");
    EXPECT_STREQ(ClockStepUnitName(ClockStepUnit::Season), "season");
    EXPECT_STREQ(ClockStepUnitName(ClockStepUnit::Year), "year");
}

#endif // DIA_DEBUG
