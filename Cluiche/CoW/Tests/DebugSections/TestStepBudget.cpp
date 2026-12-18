// CowDebugSections / StepBudget: per-size world-step budget from the shipped parameter-file sidecar.
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <Debug/DebugSections/StepBudget.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>

#include <fstream>
#include <sstream>

using namespace CoW::DebugSections;

namespace {

std::string ShippedSidecarText()
{
    const std::string path = Draoi::HexWorld::Testing::Detail::FindUpwards("Cluiche/Assets/CoW/Global/World/world_step_budget.schema.json", false);
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

TEST(CowDebugSections, StepBudgetShippedSidecarGivesPerSizeDefaults)
{
    StepBudget b;
    const std::string text = ShippedSidecarText();
    ASSERT_FALSE(text.empty());
    ASSERT_TRUE(b.Load(text));
    EXPECT_DOUBLE_EQ(b.BudgetMs("Small"), 50.0);
    EXPECT_DOUBLE_EQ(b.BudgetMs("Standard"), 150.0);
    EXPECT_DOUBLE_EQ(b.BudgetMs("Large"), 400.0);
}

TEST(CowDebugSections, StepBudgetSizeLabelIsCaseInsensitive)
{
    StepBudget b;
    ASSERT_TRUE(b.Load(ShippedSidecarText()));
    EXPECT_DOUBLE_EQ(b.BudgetMs("large"), 400.0);
    EXPECT_DOUBLE_EQ(b.BudgetMs("STANDARD"), 150.0);
}

TEST(CowDebugSections, StepBudgetUnknownOrEmptySizeIsNone)
{
    StepBudget b;
    ASSERT_TRUE(b.Load(ShippedSidecarText()));
    EXPECT_DOUBLE_EQ(b.BudgetMs(""), 0.0);
    EXPECT_DOUBLE_EQ(b.BudgetMs("Huge"), 0.0);
}

TEST(CowDebugSections, StepBudgetUnloadedIsNoneAndHasNoFile)
{
    StepBudget b;
    EXPECT_DOUBLE_EQ(b.BudgetMs("Small"), 0.0);
    EXPECT_EQ(b.File(), nullptr);
}

TEST(CowDebugSections, StepBudgetMalformedSidecarFailsAndStaysUnloaded)
{
    StepBudget b;
    EXPECT_FALSE(b.Load("{ not json"));
    EXPECT_EQ(b.File(), nullptr);
    EXPECT_DOUBLE_EQ(b.BudgetMs("Small"), 0.0);
}

TEST(CowDebugSections, StepBudgetLiveTweakChangesBudget)
{
    StepBudget b;
    ASSERT_TRUE(b.Load(ShippedSidecarText()));
    // The file is the live source: a Set through it (what the param commands do) is seen by the next query.
    Dia::Attribute::ParameterFile* file = const_cast<Dia::Attribute::ParameterFile*>(b.File());
    ASSERT_NE(file, nullptr);
    Dia::Attribute::ParamError err;
    ASSERT_TRUE(file->Set(Dia::Core::StringCRC("stepBudgetLargeMs"), Json::Value(900.0), err));
    EXPECT_DOUBLE_EQ(b.BudgetMs("Large"), 900.0);
    EXPECT_FALSE(file->Set(Dia::Core::StringCRC("stepBudgetLargeMs"), Json::Value(99999.0), err));   // above the sidecar max
    EXPECT_DOUBLE_EQ(b.BudgetMs("Large"), 900.0);
}

#endif // DIA_DEBUG
