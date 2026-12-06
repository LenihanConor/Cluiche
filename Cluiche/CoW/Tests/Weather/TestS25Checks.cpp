// Weather testbed checks tests (Feature 2): the shipped check list runs through the Draoi harness.
// The guard and harness tests live in Draoi/Tests/DraoiTests/TestSimRunnerKitChecks.cpp.
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <DraoiHexWorldSimRunner/Testing/CheckHarness.h>

#include <string>
#include <vector>

namespace
{
using Draoi::HexWorld::SimRunner::Testing::CheckRow;
using Draoi::HexWorld::SimRunner::Testing::HarnessProblems;

// Rows for the shipped checks. Tasks 7-15 add one row per check as the check arrives.
std::vector<CheckRow> Rows()
{
    return {};
}
}  // namespace

TEST(WeatherTestbedChecks, EveryRegisteredCheckHasAPassAndFailRowThatBehaves)
{
    using namespace CoW::WeatherTestbed;
    const std::vector<std::string> problems = HarnessProblems(WeatherTestbedWeatherChecks::AllChecks(), Rows());
    for (const std::string& p : problems) ADD_FAILURE() << p;
    EXPECT_TRUE(problems.empty());
}
