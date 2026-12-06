#include <gtest/gtest.h>
#include <Shared/History/HistoryWorldId.h>
#include <cstring>
#include <string>

using namespace CoW::History;

namespace {
std::string Fmt(const HistoryWorldIdInput& in, size_t cap = 96) { char b[96]; FormatHistoryWorldId(in, b, cap < sizeof(b) ? cap : sizeof(b)); return b; }
}

TEST(HistoryWorldId, Baked)
{
    HistoryWorldIdInput in; in.kind = HistoryWorldIdInput::Kind::Baked;
    std::strcpy(in.bakedId, "cow_main"); in.bakedHash = 0xAB;
    EXPECT_EQ(Fmt(in), "baked:cow_main@000000ab");
}
TEST(HistoryWorldId, BakedFullHash)
{
    HistoryWorldIdInput in; in.kind = HistoryWorldIdInput::Kind::Baked;
    std::strcpy(in.bakedId, "w"); in.bakedHash = 0xDEADBEEF;
    EXPECT_EQ(Fmt(in), "baked:w@deadbeef");
}
TEST(HistoryWorldId, Preset)
{
    HistoryWorldIdInput in; in.kind = HistoryWorldIdInput::Kind::Preset;
    std::strcpy(in.presetId, "island"); in.seed = 1234; std::strcpy(in.sizeName, "Small");
    EXPECT_EQ(Fmt(in), "preset:island:1234:Small");
}
TEST(HistoryWorldId, Edited)
{
    HistoryWorldIdInput in; in.kind = HistoryWorldIdInput::Kind::Edited; in.editCount = 7;
    EXPECT_EQ(Fmt(in), "edited:7");
}
TEST(HistoryWorldId, SmallBufferTruncatesAndTerminates)
{
    HistoryWorldIdInput in; in.kind = HistoryWorldIdInput::Kind::Preset;
    std::strcpy(in.presetId, "island"); in.seed = 1234; std::strcpy(in.sizeName, "Small");
    char b[8]; std::memset(b, 'x', sizeof(b));
    FormatHistoryWorldId(in, b, sizeof(b));
    EXPECT_EQ(std::strlen(b), 7u);
    EXPECT_STREQ(b, "preset:");
    char z[1] = { 'x' }; FormatHistoryWorldId(in, z, 1); EXPECT_EQ(z[0], '\0');
    FormatHistoryWorldId(in, nullptr, 0);   // must not crash
}
TEST(HistoryWorldId, DifferentSourcesDifferentIds)
{
    HistoryWorldIdInput a; a.kind = HistoryWorldIdInput::Kind::Preset; std::strcpy(a.presetId, "island"); a.seed = 1; std::strcpy(a.sizeName, "Small");
    HistoryWorldIdInput b = a; b.seed = 2;
    HistoryWorldIdInput c = a; c.kind = HistoryWorldIdInput::Kind::Edited; c.editCount = 1;
    EXPECT_NE(Fmt(a), Fmt(b));
    EXPECT_NE(Fmt(a), Fmt(c));
}
