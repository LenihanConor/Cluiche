// Scenarios & Walkthrough plan row 4 (AC 1): the setup-line grammar, parse and render round trip, ParseError offsets.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Command lines).
#include <gtest/gtest.h>

#include <Shared/Scenarios/CommandLine.h>

using namespace CoW::Scenarios;

namespace
{
    CommandLine MustParse(const char* text)
    {
        CommandLine line;
        ParseError error;
        EXPECT_TRUE(ParseCommandLine(text, line, error)) << text << " -> " << error.message;
        return line;
    }
}

TEST(CommandLine, ParsesNamedArguments)
{
    const CommandLine line = MustParse("cow.weather.force action=storm cell=412 intensity=1.0 weeks=3");
    EXPECT_EQ(line.name, "cow.weather.force");
    ASSERT_EQ(line.args.size(), 4u);
    EXPECT_EQ(line.args[0].key, "action");
    EXPECT_EQ(line.args[0].value, "storm");
    EXPECT_FALSE(line.args[0].positional);
    EXPECT_EQ(line.args[3].key, "weeks");
    EXPECT_EQ(line.args[3].value, "3");
}

TEST(CommandLine, ParsesPositionalArguments)
{
    const CommandLine line = MustParse("cow.weather.load_preset rain_shadow");
    ASSERT_EQ(line.args.size(), 1u);
    EXPECT_TRUE(line.args[0].positional);
    EXPECT_TRUE(line.args[0].key.empty());
    EXPECT_EQ(line.args[0].value, "rain_shadow");
}

TEST(CommandLine, ParsesQuotedValuesWithSpacesAndEscapes)
{
    const CommandLine line = MustParse("cmd text=\"two words\" other=\"say \\\"hi\\\" \\\\ done\" \"third one\"");
    ASSERT_EQ(line.args.size(), 3u);
    EXPECT_EQ(line.args[0].value, "two words");
    EXPECT_EQ(line.args[1].value, "say \"hi\" \\ done");
    EXPECT_TRUE(line.args[2].positional);
    EXPECT_EQ(line.args[2].value, "third one");
}

TEST(CommandLine, QuotedValueMayContainEquals)
{
    const CommandLine line = MustParse("cmd selector=\"a=b c\"");
    ASSERT_EQ(line.args.size(), 1u);
    EXPECT_EQ(line.args[0].key, "selector");
    EXPECT_EQ(line.args[0].value, "a=b c");
}

TEST(CommandLine, UnquotedNamedValueMayContainEquals)
{
    const CommandLine line = MustParse("cmd key=a=b");
    ASSERT_EQ(line.args.size(), 1u);
    EXPECT_EQ(line.args[0].value, "a=b");
}

TEST(CommandLine, RenderRoundTripsCanonicalLines)
{
    const char* lines[] = {
        "cow.weather.load_preset name=rain_shadow",
        "cow.weather.force action=storm cell=412 intensity=1.0 weeks=3",
        "cow.weather.params action=set key=boundary.edge_inflow value=0",
        "cmd positional \"two words\" key=\"two words\"",
        "cmd \"a=b\" key=\"say \\\"hi\\\"\"",
        "cmd key=\"\"",
        "bare",
    };
    for (const char* text : lines)
    {
        const CommandLine parsed = MustParse(text);
        EXPECT_EQ(RenderCommandLine(parsed), text);
        const CommandLine again = MustParse(RenderCommandLine(parsed).c_str());
        EXPECT_EQ(RenderCommandLine(again), text);
    }
}

TEST(CommandLine, RenderQuotesOnlyWhenNeeded)
{
    CommandLine line;
    line.name = "cmd";
    CommandArg a; a.key = "k"; a.value = "plain"; line.args.push_back(a);
    CommandArg b; b.key = "k2"; b.value = "has space"; line.args.push_back(b);
    EXPECT_EQ(RenderCommandLine(line), "cmd k=plain k2=\"has space\"");
}

TEST(CommandLine, EmptyCommandIsAnErrorAtOffsetZero)
{
    CommandLine line;
    ParseError error;
    EXPECT_FALSE(ParseCommandLine("", line, error));
    EXPECT_EQ(error.offset, 0u);
    EXPECT_FALSE(ParseCommandLine("   ", line, error));
    EXPECT_FALSE(ParseCommandLine(nullptr, line, error));
    EXPECT_NE(error.message.find("empty"), std::string::npos);
}

TEST(CommandLine, UnterminatedQuoteReportsTheOpeningQuoteOffset)
{
    CommandLine line;
    ParseError error;
    EXPECT_FALSE(ParseCommandLine("cmd key=\"never closed", line, error));
    EXPECT_EQ(error.offset, 8u);
    EXPECT_NE(error.message.find("unterminated"), std::string::npos);
}

TEST(CommandLine, DuplicateNamedArgumentReportsTheSecondTokenOffset)
{
    CommandLine line;
    ParseError error;
    EXPECT_FALSE(ParseCommandLine("cmd a=1 b=2 a=3", line, error));
    EXPECT_EQ(error.offset, 12u);
    EXPECT_NE(error.message.find("duplicate"), std::string::npos);
}

TEST(CommandLine, TextAfterAClosingQuoteIsAnError)
{
    CommandLine line;
    ParseError error;
    EXPECT_FALSE(ParseCommandLine("cmd k=\"a\"b", line, error));
    EXPECT_EQ(error.offset, 9u);
}

TEST(CommandLine, CommandMustBeABareName)
{
    CommandLine line;
    ParseError error;
    EXPECT_FALSE(ParseCommandLine("name=value other", line, error));
    EXPECT_EQ(error.offset, 0u);
    EXPECT_FALSE(ParseCommandLine("\"quoted\" arg", line, error));
    EXPECT_FALSE(ParseCommandLine("cmd =value", line, error));
    EXPECT_EQ(error.offset, 4u);
}
