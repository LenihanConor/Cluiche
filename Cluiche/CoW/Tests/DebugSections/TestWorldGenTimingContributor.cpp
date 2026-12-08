// CowDebugSections / WorldGenTimingContributor: contributes S-1 stage rows to "health" on Start, refreshes values,
// removes everything on Stop.
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <Modules/DebugSections/HealthSection.h>
#include <Modules/DebugSections/WorldGenTimingContributor.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>

#include <vector>

using namespace CoW::DebugSections;
using Dia::Core::StringCRC;

namespace {

struct Timings
{
    std::vector<std::string> names{"Alpha", "Beta"};
    std::vector<float> ms{1.0f, 2.5f};
    std::vector<bool> ran{true, false};

    WorldGenTimingSource Source()
    {
        WorldGenTimingSource s;
        s.stageCount = [this]() { return static_cast<int>(names.size()); };
        s.stageName = [this](int i) { return names[static_cast<size_t>(i)]; };
        s.stageMs = [this](int i) { return ms[static_cast<size_t>(i)]; };
        s.stageRan = [this](int i) { return static_cast<bool>(ran[static_cast<size_t>(i)]); };
        return s;
    }
};

struct Fixture
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section{HealthSource{}, registry};
    Timings timings;
    Fixture() { registry.Register(section); }
};

} // namespace

TEST(CowDebugSections, WorldGenTimingStartContributesStageRowsPlusTotal)
{
    Fixture f;
    WorldGenTimingContributor c(f.registry, f.section, f.timings.Source());
    EXPECT_EQ(c.Start(), 3);
    EXPECT_TRUE(c.IsStarted());
    const auto& list = f.registry.GetContributions(StringCRC("health"));
    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(list[0].owner, WorldGenTimingContributor::kOwner);
    EXPECT_EQ(list[0].kind, Dia::VisualDebugger::ContributionKind::kCellRow);
    EXPECT_EQ(list[0].label, "S-1 Alpha");
    EXPECT_EQ(list[1].label, "S-1 Beta");
    EXPECT_EQ(list[2].label, "S-1 total");
}

TEST(CowDebugSections, WorldGenTimingValuesAppearInSectionJson)
{
    Fixture f;
    WorldGenTimingContributor c(f.registry, f.section, f.timings.Source());
    c.Start();
    Json::Value out;
    f.section.GetJSONState(out);
    ASSERT_EQ(out["rows"].size(), 3u);
    EXPECT_EQ(out["rows"][0u]["value"].asString(), "1.00 ms");
    EXPECT_EQ(out["rows"][1u]["value"].asString(), "2.50 ms (skipped)");
    EXPECT_EQ(out["rows"][2u]["value"].asString(), "3.50 ms");
}

TEST(CowDebugSections, WorldGenTimingUpdateRefreshesValues)
{
    Fixture f;
    WorldGenTimingContributor c(f.registry, f.section, f.timings.Source());
    c.Start();
    f.timings.ms = {4.0f, 6.0f};
    f.timings.ran = {true, true};
    c.Update();
    Json::Value out;
    f.section.GetJSONState(out);
    EXPECT_EQ(out["rows"][0u]["value"].asString(), "4.00 ms");
    EXPECT_EQ(out["rows"][1u]["value"].asString(), "6.00 ms");
    EXPECT_EQ(out["rows"][2u]["value"].asString(), "10.00 ms");
}

TEST(CowDebugSections, WorldGenTimingStopRemovesRowsAndValues)
{
    Fixture f;
    WorldGenTimingContributor c(f.registry, f.section, f.timings.Source());
    c.Start();
    c.Stop();
    EXPECT_FALSE(c.IsStarted());
    EXPECT_TRUE(f.registry.GetContributions(StringCRC("health")).empty());
    Json::Value out;
    f.section.GetJSONState(out);
    EXPECT_EQ(out["rows"].size(), 0u);
    // A later re-contribution by someone else must not resurrect old values.
    f.registry.Contribute(StringCRC("health"), [] {
        Dia::VisualDebugger::SectionContribution x;
        x.owner = WorldGenTimingContributor::kOwner; x.kind = Dia::VisualDebugger::ContributionKind::kCellRow;
        x.id = StringCRC("stage.Alpha"); x.label = "again"; return x; }());
    f.section.GetJSONState(out);
    ASSERT_EQ(out["rows"].size(), 1u);
    EXPECT_EQ(out["rows"][0u]["value"].asString(), "");
}

TEST(CowDebugSections, WorldGenTimingStopLeavesOtherOwnersRows)
{
    Fixture f;
    Dia::VisualDebugger::SectionContribution other;
    other.owner = StringCRC("someoneElse");
    other.kind = Dia::VisualDebugger::ContributionKind::kCellRow;
    other.id = StringCRC("x");
    other.label = "Other";
    ASSERT_TRUE(f.registry.Contribute(StringCRC("health"), other));
    f.section.SetRowValue(other.owner, other.id, "keep");
    WorldGenTimingContributor c(f.registry, f.section, f.timings.Source());
    c.Start();
    c.Stop();
    Json::Value out;
    f.section.GetJSONState(out);
    ASSERT_EQ(out["rows"].size(), 1u);
    EXPECT_EQ(out["rows"][0u]["label"].asString(), "Other");
    EXPECT_EQ(out["rows"][0u]["value"].asString(), "keep");
}

TEST(CowDebugSections, WorldGenTimingStopIsIdempotentAndDestructorStops)
{
    Fixture f;
    {
        WorldGenTimingContributor c(f.registry, f.section, f.timings.Source());
        c.Start();
        c.Stop();
        c.Stop();
        c.Start();
        EXPECT_EQ(f.registry.GetContributions(StringCRC("health")).size(), 3u);
    }
    EXPECT_TRUE(f.registry.GetContributions(StringCRC("health")).empty());
}

TEST(CowDebugSections, WorldGenTimingSecondStartWhileStartedAddsNothing)
{
    Fixture f;
    WorldGenTimingContributor c(f.registry, f.section, f.timings.Source());
    EXPECT_EQ(c.Start(), 3);
    EXPECT_EQ(c.Start(), 0);
    EXPECT_EQ(f.registry.GetContributions(StringCRC("health")).size(), 3u);
}

TEST(CowDebugSections, WorldGenTimingStartWithoutHealthSectionContributesNothing)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;   // "health" not registered
    HealthSection section{HealthSource{}, registry};
    Timings timings;
    WorldGenTimingContributor c(registry, section, timings.Source());
    EXPECT_EQ(c.Start(), 0);
    EXPECT_FALSE(c.IsStarted());
    c.Update();   // no-op, must not crash
    c.Stop();
}

TEST(CowDebugSections, WorldGenTimingUpdateBeforeStartIsNoOp)
{
    Fixture f;
    WorldGenTimingContributor c(f.registry, f.section, f.timings.Source());
    c.Update();
    Json::Value out;
    f.section.GetJSONState(out);
    EXPECT_EQ(out["rows"].size(), 0u);
}

TEST(CowDebugSections, WorldGenTimingZeroStagesStillContributesTotal)
{
    Fixture f;
    f.timings.names.clear(); f.timings.ms.clear(); f.timings.ran.clear();
    WorldGenTimingContributor c(f.registry, f.section, f.timings.Source());
    EXPECT_EQ(c.Start(), 1);
    Json::Value out;
    f.section.GetJSONState(out);
    ASSERT_EQ(out["rows"].size(), 1u);
    EXPECT_EQ(out["rows"][0u]["value"].asString(), "0.00 ms");
}

TEST(CowDebugSections, WorldGenTimingEmptySourceStartsNothing)
{
    Fixture f;
    WorldGenTimingContributor c(f.registry, f.section, WorldGenTimingSource{});
    EXPECT_EQ(c.Start(), 0);
    EXPECT_FALSE(c.IsStarted());
}

#endif // DIA_DEBUG
