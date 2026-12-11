#include <gtest/gtest.h>
#include <DraoiHexWorldSimRunner/DraoiHexWorldSimRunner.h>

TEST(SimRunnerPackage, Links)
{
    EXPECT_EQ(Draoi::HexWorld::SimRunner::PackageLinkMarker(), 1);
}
