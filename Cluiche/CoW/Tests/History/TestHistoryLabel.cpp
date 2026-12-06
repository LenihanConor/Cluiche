#include <gtest/gtest.h>
#include <Shared/History/HistoryLabel.h>
#include <cstring>

using namespace CoW;
using namespace CoW::History;

namespace {
std::string Label(uint64_t day) { char b[32]; FormatHistoryLabel(day, b, sizeof(b)); return b; }
}

TEST(HistoryLabel, DayZeroIsY1W1) { EXPECT_EQ(Label(0), "Y1 W1"); }
TEST(HistoryLabel, YearBoundaryIsY2W1) { EXPECT_EQ(Label(364), "Y2 W1"); }
TEST(HistoryLabel, LastWeekOfYearIsW52) { EXPECT_EQ(Label(363), "Y1 W52"); }
TEST(HistoryLabel, MidYearWeek) { EXPECT_EQ(Label(7), "Y1 W2"); EXPECT_EQ(Label(13), "Y1 W2"); }
TEST(HistoryLabel, TinyBufferTruncatesAndTerminates)
{
    char b[3]; FormatHistoryLabel(364, b, sizeof(b));
    EXPECT_EQ(std::strlen(b), 2u);
}
TEST(HistoryLabel, BandCenturyDecadeYear)
{
    EXPECT_EQ(HistoryBandForDay(0), TimeBand::Century);
    EXPECT_EQ(HistoryBandForDay(kDaysPerCentury), TimeBand::Century);
    EXPECT_EQ(HistoryBandForDay(kDaysPerDecade), TimeBand::Decade);
    EXPECT_EQ(HistoryBandForDay(kDaysPerDecade * 3), TimeBand::Decade);
    EXPECT_EQ(HistoryBandForDay(kDaysPerYear), TimeBand::Year);
}
TEST(HistoryLabel, BandSeasonWeekDay)
{
    EXPECT_EQ(HistoryBandForDay(kDaysPerSeason), TimeBand::Season);
    EXPECT_EQ(HistoryBandForDay(kDaysPerYear + kDaysPerSeason * 2), TimeBand::Season);
    EXPECT_EQ(HistoryBandForDay(kDaysPerWeek), TimeBand::Week);
    EXPECT_EQ(HistoryBandForDay(kDaysPerWeek * 5), TimeBand::Week);
    EXPECT_EQ(HistoryBandForDay(3), TimeBand::Day);
}
