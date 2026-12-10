// WeatherTestbed Feature 1, plan row 11 (ACs 12, 13): StepOneWeek on WeatherTestbedModule through the
// IWeatherTestbedCommandSink seam, driven by a fake sink, fake bundle loader and fake world step.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (step one week).
#include "pch.h"
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedModule.h>
#include <Testbeds/WeatherTestbed/IWeatherTestbedCommandSink.h>
#include <Testbeds/WeatherTestbed/Testing/FakeBundleLoader.h>
#include <World/Weather/WeatherModule.h>   // before anything that pulls windows.h

#include <string>
#include <vector>

using namespace CoW;
using Dia::Core::StringCRC;

namespace
{
    class ModuleProbe : public WeatherTestbedModule
    {
    public:
        explicit ModuleProbe(const StringCRC& id) : WeatherTestbedModule(id) {}
        void CallUpdate()
        {
            Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
            DoUpdate(ctx);
        }
    };

    class FakeWorldStep : public IWeatherTestbedWorldStep
    {
    public:
        bool SetDeferred(bool deferred, const char**) override { mDeferred = deferred; return true; }
        bool IsDeferred() const override { return mDeferred; }
        bool IsIdle() const override { return true; }
    private:
        bool mDeferred = false;
    };

    class FakeSink : public IWeatherTestbedCommandSink
    {
    public:
        bool Post(const WeatherTestbedCardCommand& command, std::string* outError) override
        {
            posted.push_back(command);
            if (failAt >= 0 && static_cast<int>(posted.size()) - 1 == failAt)
            {
                if (outError != nullptr) { *outError = "sink down"; }
                return false;
            }
            return true;
        }
        std::vector<WeatherTestbedCardCommand> posted;
        int failAt = -1;
    };

    struct Rig
    {
        Testing::FakeBundleLoader loader;
        FakeWorldStep step;
        FakeSink sink;
        ModuleProbe module{ StringCRC("WeatherTestbedStepWeekTest") };

        Rig()
        {
            WeatherTestbedBundleStatus s;
            s.bundleId = "coast_range"; s.size = "Small"; s.terrainHash = 1; s.revision = 1;
            loader.AddBundle(s);
            module.SetBundleLoader(&loader);
            module.SetWorldStep(&step);
            module.SetCommandSink(&sink);
            module.SetWeatherReadyProbe([](uint32_t) { return true; });
        }
        void MakeReady()
        {
            ASSERT_TRUE(module.LoadBundle("coast_range"));
            for (int i = 0; i < 4 && module.GetBundleState() != WeatherTestbedBundleState::kReady; ++i) { module.CallUpdate(); }
            ASSERT_EQ(module.GetBundleState(), WeatherTestbedBundleState::kReady);
        }
    };
}

TEST(WeatherTestbedStepWeek, RefusedBeforeReadyPostsNothing)
{
    Rig r;
    std::string reason;
    EXPECT_FALSE(r.module.StepOneWeek(&reason));
    EXPECT_FALSE(reason.empty());
    EXPECT_TRUE(r.sink.posted.empty());
}

TEST(WeatherTestbedStepWeek, RefusedWhileBundleRequestedPostsNothing)
{
    Rig r;
    r.loader.pollsToComplete = 5;
    ASSERT_TRUE(r.module.LoadBundle("coast_range"));
    std::string reason;
    EXPECT_FALSE(r.module.StepOneWeek(&reason));
    EXPECT_FALSE(reason.empty());
    EXPECT_TRUE(r.sink.posted.empty());
}

TEST(WeatherTestbedStepWeek, SyncPostsStepKickThenPause)
{
    Rig r;
    r.MakeReady();
    ASSERT_EQ(r.module.GetStepMode(), WeatherTestbedStepMode::kSync);
    EXPECT_TRUE(r.module.StepOneWeek());
    const auto expected = WeatherTestbedCardModel::StepOneWeekCommands(WeatherTestbedStepMode::kSync);
    ASSERT_EQ(r.sink.posted.size(), 2u);
    ASSERT_EQ(expected.size(), 2u);
    for (size_t i = 0; i < 2; ++i)
    {
        EXPECT_EQ(r.sink.posted[i].target, expected[i].target);
        EXPECT_EQ(r.sink.posted[i].domain, expected[i].domain);
        EXPECT_EQ(r.sink.posted[i].name, expected[i].name);
        EXPECT_EQ(r.sink.posted[i].args, expected[i].args);
    }
    EXPECT_EQ(r.sink.posted[0].target, WeatherTestbedCardCommand::Target::kSimCommand);
    EXPECT_EQ(r.sink.posted[0].args["action"].asString(), "kick");
    EXPECT_EQ(r.sink.posted[1].target, WeatherTestbedCardCommand::Target::kDomainCommand);
    EXPECT_EQ(r.sink.posted[1].name, "setScale");
    EXPECT_EQ(r.sink.posted[1].args["value"].asInt(), 0);
}

TEST(WeatherTestbedStepWeek, DeferredPostsOnlyGameSpeedStepSevenDays)
{
    Rig r;
    r.MakeReady();
    ASSERT_TRUE(r.module.SetStepMode(WeatherTestbedStepMode::kDeferred));
    EXPECT_TRUE(r.module.StepOneWeek());
    ASSERT_EQ(r.sink.posted.size(), 1u);
    EXPECT_EQ(r.sink.posted[0].target, WeatherTestbedCardCommand::Target::kDomainCommand);
    EXPECT_EQ(r.sink.posted[0].domain, WeatherTestbedCardModel::kGameSpeedDomain);
    EXPECT_EQ(r.sink.posted[0].name, "step");
    EXPECT_EQ(r.sink.posted[0].args["days"].asInt(), 7);
}

TEST(WeatherTestbedStepWeek, SinkFailureReturnsFalseWithErrorAndStopsPosting)
{
    Rig r;
    r.MakeReady();
    r.sink.failAt = 0;
    std::string reason;
    EXPECT_FALSE(r.module.StepOneWeek(&reason));
    EXPECT_EQ(reason, "sink down");
    EXPECT_EQ(r.sink.posted.size(), 1u);   // the pause was not posted after the failed kick
}

TEST(WeatherTestbedStepWeek, NoSinkIsRefusedWithReason)
{
    Rig r;
    r.MakeReady();
    r.module.SetCommandSink(nullptr);
    std::string reason;
    EXPECT_FALSE(r.module.StepOneWeek(&reason));
    EXPECT_FALSE(reason.empty());
}

TEST(WeatherTestbedStepWeek, StepDoesNotChangeModeOrBundleState)
{
    Rig r;
    r.MakeReady();
    EXPECT_TRUE(r.module.StepOneWeek());
    EXPECT_EQ(r.module.GetStepMode(), WeatherTestbedStepMode::kSync);
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    ASSERT_TRUE(r.module.SetStepMode(WeatherTestbedStepMode::kDeferred));
    EXPECT_TRUE(r.module.StepOneWeek());
    EXPECT_EQ(r.module.GetStepMode(), WeatherTestbedStepMode::kDeferred);
}
