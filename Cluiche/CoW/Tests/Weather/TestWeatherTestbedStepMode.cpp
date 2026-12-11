// WeatherTestbed Feature 1, plan row 10 (ACs 12, 14 stage half, 16): step-mode switching on WeatherTestbedModule through
// the IWeatherTestbedWorldStep seam, driven by a fake world step.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (step mode).
#include "pch.h"
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedModule.h>
#include <World/Weather/WeatherModule.h>   // before anything that pulls windows.h

#include <string>

using namespace CoW;
using Dia::Core::StringCRC;

namespace
{
    class FakeWorldStep : public IWeatherTestbedWorldStep
    {
    public:
        bool SetDeferred(bool deferred, const char** outReason) override
        {
            ++setCalls; lastRequested = deferred;
            if (!idle) { if (outReason != nullptr) { *outReason = kReason; } return false; }
            mDeferred = deferred;
            return true;
        }
        bool IsDeferred() const override { return mDeferred; }
        bool IsIdle() const override { return idle; }

        static constexpr const char* kReason = "a week is still pending; wait for it to apply";
        bool idle = true;
        int setCalls = 0;
        bool lastRequested = false;
    private:
        bool mDeferred = false;
    };

    struct Rig
    {
        FakeWorldStep step;
        WeatherTestbedModule module{ StringCRC("WeatherTestbedStepModeTest") };
        Rig() { module.SetWorldStep(&step); }
    };
}

TEST(WeatherTestbedStepMode, DefaultsToSync)
{
    Rig r;
    EXPECT_EQ(r.module.GetStepMode(), WeatherTestbedStepMode::kSync);
    EXPECT_EQ(r.step.setCalls, 0);
}

TEST(WeatherTestbedStepMode, SwitchesSyncToDeferredAndBack)
{
    Rig r;
    EXPECT_TRUE(r.module.SetStepMode(WeatherTestbedStepMode::kDeferred));
    EXPECT_EQ(r.module.GetStepMode(), WeatherTestbedStepMode::kDeferred);
    EXPECT_TRUE(r.step.lastRequested);
    EXPECT_TRUE(r.module.SetStepMode(WeatherTestbedStepMode::kSync));
    EXPECT_EQ(r.module.GetStepMode(), WeatherTestbedStepMode::kSync);
    EXPECT_FALSE(r.step.lastRequested);
    EXPECT_EQ(r.step.setCalls, 2);
}

TEST(WeatherTestbedStepMode, RefusalReturnsReasonVerbatimAndKeepsMode)
{
    Rig r;
    r.step.idle = false;
    std::string reason;
    EXPECT_FALSE(r.module.SetStepMode(WeatherTestbedStepMode::kDeferred, &reason));
    EXPECT_EQ(reason, FakeWorldStep::kReason);
    EXPECT_EQ(r.module.GetLastStepModeError(), FakeWorldStep::kReason);
    EXPECT_EQ(r.module.GetStepMode(), WeatherTestbedStepMode::kSync);
}

TEST(WeatherTestbedStepMode, RefusedSwitchBackKeepsDeferred)
{
    Rig r;
    ASSERT_TRUE(r.module.SetStepMode(WeatherTestbedStepMode::kDeferred));
    r.step.idle = false;
    EXPECT_FALSE(r.module.SetStepMode(WeatherTestbedStepMode::kSync));
    EXPECT_EQ(r.module.GetStepMode(), WeatherTestbedStepMode::kDeferred);
    r.step.idle = true;
    EXPECT_TRUE(r.module.SetStepMode(WeatherTestbedStepMode::kSync));
    EXPECT_TRUE(r.module.GetLastStepModeError().empty());
}

TEST(WeatherTestbedStepMode, LabelFollowsMode)
{
    Rig r;
    EXPECT_STREQ(r.module.StepLabel(), "step one week");
    ASSERT_TRUE(r.module.SetStepMode(WeatherTestbedStepMode::kDeferred));
    EXPECT_STREQ(r.module.StepLabel(), "advance 7 days");
}

TEST(WeatherTestbedStepMode, SwitchMakesOnlyOneSetDeferredCall)
{
    Rig r;
    r.module.SetStepMode(WeatherTestbedStepMode::kDeferred);
    EXPECT_EQ(r.step.setCalls, 1);
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kIdle);
}

TEST(WeatherTestbedStepMode, NoWorldStepRefusesWithReason)
{
    WeatherTestbedModule module{ StringCRC("WeatherTestbedStepModeNone") };
    std::string reason;
    EXPECT_FALSE(module.SetStepMode(WeatherTestbedStepMode::kDeferred, &reason));
    EXPECT_FALSE(reason.empty());
    EXPECT_EQ(module.GetStepMode(), WeatherTestbedStepMode::kSync);
}
