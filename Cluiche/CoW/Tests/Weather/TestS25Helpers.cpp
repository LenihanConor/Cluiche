// Weather testbed helpers tests (Feature 2): SeasonOfWeek. The ScriptedTrace and check-type tests live in
// Draoi/Tests/DraoiTests/TestSimRunnerKit*.cpp.
#include <gtest/gtest.h>

#include <Shared/CoWCalendar.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedHelpers.h>

#include <cstdint>

using namespace CoW::WeatherTestbed;

// ---- SeasonOfWeek (AD-08) ----

namespace
{
using Draoi::HexWorld::Weather::Season;

Season SeasonOrFail(uint32_t week)
{
    Season s = Season::Spring;
    EXPECT_TRUE(SeasonOfWeek(week, s)) << "week " << week;
    return s;
}
}

TEST(WeatherTestbedHelpersSeason, SeasonBoundaries)
{
    EXPECT_EQ(SeasonOrFail(1),  Season::Spring);
    EXPECT_EQ(SeasonOrFail(13), Season::Spring);
    EXPECT_EQ(SeasonOrFail(14), Season::Summer);
    EXPECT_EQ(SeasonOrFail(26), Season::Summer);
    EXPECT_EQ(SeasonOrFail(27), Season::Autumn);
    EXPECT_EQ(SeasonOrFail(39), Season::Autumn);
    EXPECT_EQ(SeasonOrFail(40), Season::Winter);
    EXPECT_EQ(SeasonOrFail(52), Season::Winter);
}

TEST(WeatherTestbedHelpersSeason, RejectsWeeksOutsideOneToFiftyTwo)
{
    Season s = Season::Autumn;
    EXPECT_FALSE(SeasonOfWeek(0, s));
    EXPECT_FALSE(SeasonOfWeek(53, s));
    EXPECT_FALSE(SeasonOfWeek(1000, s));
    EXPECT_EQ(s, Season::Autumn) << "rejected input must not write the out-param";
}

TEST(WeatherTestbedHelpersSeason, AgreesWithGameSpeedCalendarForEveryDayOfTheYear)
{
    for (uint64_t day = 0; day < CoW::kDaysPerYear; ++day)
    {
        const uint32_t week = static_cast<uint32_t>(day / 7 + 1);
        Season s = Season::Spring;
        ASSERT_TRUE(SeasonOfWeek(week, s)) << "day " << day;
        ASSERT_EQ(static_cast<uint64_t>(s), CoW::SeasonOf(day) % 4) << "day " << day << " week " << week;
    }
}
