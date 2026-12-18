// TestRGBA.cpp - Google Test unit tests for RGBA
//
// Tests RGBA color representation from DiaGraphics

#include <gtest/gtest.h>
#include <DiaGraphics/Misc/RGBA.h>

using namespace Dia::Graphics;

// ==============================================================================
// RGBA Color Constants Tests
// ==============================================================================

TEST(RGBA, Green_MatchesComponents)
{
    RGBA green = RGBA::Green;

    EXPECT_EQ(green, RGBA(0, 255, 0, 255));
}

TEST(RGBA, Blue_MatchesComponents)
{
    RGBA blue = RGBA::Blue;

    EXPECT_EQ(blue, RGBA(0, 0, 255, 255));
}

TEST(RGBA, Red_MatchesComponents)
{
    RGBA red = RGBA::Red;

    EXPECT_EQ(red, RGBA(255, 0, 0, 255));
}

TEST(RGBA, White_MatchesComponents)
{
    RGBA white = RGBA::White;

    EXPECT_EQ(white, RGBA(255, 255, 255, 255));
}

TEST(RGBA, Black_MatchesComponents)
{
    RGBA black = RGBA::Black;

    EXPECT_EQ(black, RGBA(0, 0, 0, 255));
}

// ==============================================================================
// RGBA equality: all channels must match (regression: == used to OR the channels)
// ==============================================================================

TEST(RGBA, Equality_IdenticalColoursAreEqual)
{
    EXPECT_TRUE(RGBA(10, 20, 30, 40) == RGBA(10, 20, 30, 40));
    EXPECT_FALSE(RGBA(10, 20, 30, 40) != RGBA(10, 20, 30, 40));
}

TEST(RGBA, Equality_DifferingInOneChannelIsNotEqual)
{
    const RGBA base(10, 20, 30, 40);
    const RGBA diffR(11, 20, 30, 40);
    const RGBA diffG(10, 21, 30, 40);
    const RGBA diffB(10, 20, 31, 40);
    const RGBA diffA(10, 20, 30, 41);

    EXPECT_FALSE(base == diffR);
    EXPECT_FALSE(base == diffG);
    EXPECT_FALSE(base == diffB);
    EXPECT_FALSE(base == diffA);
    EXPECT_TRUE(base != diffR);
    EXPECT_TRUE(base != diffG);
    EXPECT_TRUE(base != diffB);
    EXPECT_TRUE(base != diffA);
}

TEST(RGBA, Equality_SharingThreeChannelsIsNotEqual)
{
    EXPECT_FALSE(RGBA::Red == RGBA(255, 0, 0, 0));
    EXPECT_FALSE(RGBA::Red == RGBA::Green);
}
