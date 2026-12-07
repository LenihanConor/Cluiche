#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h>

namespace CoW {

class HexWorldAssetBundleModuleTest : public testing::Test
{
};

TEST_F(HexWorldAssetBundleModuleTest, kTypeId_NonZero)
{
    EXPECT_NE(HexWorldAssetBundleModule::kTypeId.Value(), 0u);
}

TEST_F(HexWorldAssetBundleModuleTest, kAllowedPUs_Sim)
{
    EXPECT_EQ(HexWorldAssetBundleModule::kAllowedPUs, Dia::ApplicationFlow::PUAffinity::kSim);
}

} // namespace CoW
