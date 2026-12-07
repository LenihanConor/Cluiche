#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/InitialBundlePicker.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFakes.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    struct Rig
    {
        FakeSessionFiles files;
        FakeClock clock;
        SessionHint hint{ files, clock.Fn() };
    };
}

TEST(InitialBundlePicker, FreshHintBeatsStageValue)
{
    Rig r;
    r.clock.now = 10.0;
    r.hint.Write("from_hint", "stage");
    r.clock.now = 20.0;
    EXPECT_EQ("from_hint", InitialBundlePicker::Pick(r.hint, "stage_world", "def"));
    EXPECT_EQ(0u, r.files.files.count(kSessionHintPath));   // hint deleted after read
}

TEST(InitialBundlePicker, StageValueUsedWhenNoHint)
{
    Rig r;
    EXPECT_EQ("stage_world", InitialBundlePicker::Pick(r.hint, "stage_world", "def"));
}

TEST(InitialBundlePicker, AtDefaultMapsToDefaultWorld)
{
    Rig r;
    EXPECT_EQ("def", InitialBundlePicker::Pick(r.hint, "@default", "def"));
}

TEST(InitialBundlePicker, AtDefaultWithNoDefaultWorldIsNone)
{
    Rig r;
    EXPECT_EQ("", InitialBundlePicker::Pick(r.hint, "@default", ""));
}

TEST(InitialBundlePicker, NoneWhenNothingConfigured)
{
    Rig r;
    EXPECT_EQ("", InitialBundlePicker::Pick(r.hint, "", "def"));
}

TEST(InitialBundlePicker, StaleHintFallsThroughToStageAndIsDeleted)
{
    Rig r;
    r.clock.now = 0.0;
    r.hint.Write("old", "stage");
    r.clock.now = 100.0;
    EXPECT_EQ("stage_world", InitialBundlePicker::Pick(r.hint, "stage_world", "def"));
    EXPECT_EQ(0u, r.files.files.count(kSessionHintPath));
}

TEST(InitialBundlePicker, UnreadableAndNegativeAgeHintsFallThrough)
{
    Rig r;
    r.files.files[kSessionHintPath] = "garbage";
    EXPECT_EQ("", InitialBundlePicker::Pick(r.hint, "", "def"));
    r.clock.now = 9000.0;
    r.hint.Write("future", "s");
    r.clock.now = 1.0;
    EXPECT_EQ("stage_world", InitialBundlePicker::Pick(r.hint, "stage_world", "def"));
}
