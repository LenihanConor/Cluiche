// TestCellFieldBakeSmoke.cpp - Smoke test for DiaCellFieldBake module constants

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>

using namespace Dia::CellFieldBake;

TEST(CellFieldBakeSmoke, Constants)
{
    // Verify the module constants are defined and have expected values
    EXPECT_EQ(kNoOwner, 0xFFFF);
    EXPECT_EQ(kMaxPrimary, 4);
    EXPECT_EQ(kMaxSecondary, 32);
    EXPECT_EQ(kMaxTexels, 1u << 24);
}
