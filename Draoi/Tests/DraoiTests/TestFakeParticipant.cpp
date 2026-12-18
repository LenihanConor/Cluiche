#include <gtest/gtest.h>
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeParticipant.h>

using namespace Draoi::HexWorld::AssetBundle;
using Dia::Core::StringCRC;

TEST(DraoiHexWorldAssetBundleFakeParticipant, ReportsConfiguredKindAndFormat)
{
    Testing::FakeParticipant p("weather", "weather.v1");
    EXPECT_EQ(p.Kind(), StringCRC("weather"));
    EXPECT_EQ(p.PackFormat(), StringCRC("weather.v1"));

    Testing::FakeParticipant terrain("terrain");
    EXPECT_EQ(terrain.PackFormat(), StringCRC::kZero);
}

TEST(DraoiHexWorldAssetBundleFakeParticipant, RecordsCallsInOrderWithArgs)
{
    Testing::FakeParticipant p("weather");
    ApplyReport report;
    Json::Value part(Json::objectValue);
    part["x"] = 3;

    EXPECT_TRUE(p.Apply(part, report));
    p.Capture();
    p.IsReady(7);

    ASSERT_EQ(p.mCalls.size(), 3u);
    EXPECT_EQ(p.mCalls[0].mType, Testing::FakeParticipant::CallType::Apply);
    EXPECT_EQ(p.mCalls[0].mPart["x"].asInt(), 3);
    EXPECT_EQ(p.mCalls[1].mType, Testing::FakeParticipant::CallType::Capture);
    EXPECT_EQ(p.mCalls[2].mType, Testing::FakeParticipant::CallType::IsReady);
    EXPECT_EQ(p.mCalls[2].mRevision, 7u);
}

TEST(DraoiHexWorldAssetBundleFakeParticipant, RefusedApplyFillsReportError)
{
    Testing::FakeParticipant p("weather");
    p.RefuseApply("bad pack");
    ApplyReport report;
    EXPECT_FALSE(p.Apply(Json::Value(Json::objectValue), report));
    EXPECT_EQ(report.mError, "bad pack");
    EXPECT_EQ(p.mCalls.size(), 1u);
}

TEST(DraoiHexWorldAssetBundleFakeParticipant, NotReadyForConfiguredCallCount)
{
    Testing::FakeParticipant p("weather");
    p.SetNotReadyCalls(2);
    EXPECT_FALSE(p.IsReady(1));
    EXPECT_FALSE(p.IsReady(1));
    EXPECT_TRUE(p.IsReady(1));
    EXPECT_TRUE(p.IsReady(1));
}

TEST(DraoiHexWorldAssetBundleFakeParticipant, CaptureReturnsConfiguredValue)
{
    Testing::FakeParticipant p("weather");
    Json::Value v(Json::objectValue);
    v["k"] = "v";
    p.SetCaptureValue(v);
    EXPECT_EQ(p.Capture()["k"].asString(), "v");
}

TEST(DraoiHexWorldAssetBundleFakeParticipant, ApplyReportCollectsWarnings)
{
    ApplyReport report;
    report.AddWarning("w1");
    report.AddWarning("w2");
    ASSERT_EQ(report.mWarnings.size(), 2u);
    EXPECT_EQ(report.mWarnings[1], "w2");
    EXPECT_TRUE(report.mError.empty());
}
