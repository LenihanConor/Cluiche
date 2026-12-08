// CowDebugSections / HealthSection: base rows (step_ms vs budget, size, health state), contributed rows, no commands.
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <Modules/DebugSections/HealthSection.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>

using namespace CoW::DebugSections;
using Dia::Core::StringCRC;
using Dia::Observation::Health::Health;
using Dia::Observation::Health::HealthStatus;
using Dia::VisualDebugger::ContributionKind;
using Dia::VisualDebugger::SectionContribution;

namespace {

HealthSource MakeSource(double step, double budget, const char* size, HealthStatus status, const char* reason)
{
    HealthSource s;
    s.stepMs = [step]() { return step; };
    s.budgetMs = [budget]() { return budget; };
    s.sizeName = [size]() { return std::string(size); };
    s.health = [status, reason]() { return Health{status, 2u, 3u, StringCRC(reason)}; };
    return s;
}

SectionContribution Row(const char* owner, const char* id, const char* label, ContributionKind kind = ContributionKind::kCellRow)
{
    SectionContribution c;
    c.owner = StringCRC(owner);
    c.kind = kind;
    c.id = StringCRC(id);
    c.label = label;
    return c;
}

} // namespace

TEST(CowDebugSections, HealthSectionIdAndName)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(HealthSource{}, registry);
    EXPECT_EQ(section.GetId(), StringCRC("health"));
    EXPECT_STREQ(section.GetDisplayName(), "Health");
}

TEST(CowDebugSections, HealthSectionBaseRowsUnderBudget)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(MakeSource(4.5, 10.0, "Small", HealthStatus::kOK, "fine"), registry);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_DOUBLE_EQ(out["step_ms"].asDouble(), 4.5);
    EXPECT_DOUBLE_EQ(out["budget_ms"].asDouble(), 10.0);
    EXPECT_FALSE(out["over_budget"].asBool());
    EXPECT_EQ(out["size"].asString(), "Small");
    EXPECT_EQ(out["state"].asString(), "ok");
    EXPECT_EQ(out["reason"].asString(), "fine");
    EXPECT_EQ(out["errors"].asUInt(), 2u);
    EXPECT_EQ(out["warnings"].asUInt(), 3u);
    ASSERT_TRUE(out["rows"].isArray());
    EXPECT_EQ(out["rows"].size(), 0u);
}

TEST(CowDebugSections, HealthSectionOverBudgetAndDegraded)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(MakeSource(12.0, 10.0, "Large", HealthStatus::kDegraded, "late"), registry);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_TRUE(out["over_budget"].asBool());
    EXPECT_EQ(out["state"].asString(), "degraded");
    EXPECT_EQ(out["size"].asString(), "Large");
}

TEST(CowDebugSections, HealthSectionFailingState)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(MakeSource(1.0, 10.0, "Small", HealthStatus::kFailing, "bad"), registry);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_EQ(out["state"].asString(), "failing");
}

TEST(CowDebugSections, HealthSectionStepEqualToBudgetIsNotOver)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(MakeSource(10.0, 10.0, "Small", HealthStatus::kOK, "x"), registry);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_FALSE(out["over_budget"].asBool());
}

TEST(CowDebugSections, HealthSectionNoBudgetKnownGivesNullAndNotOver)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(MakeSource(99.0, 0.0, "", HealthStatus::kOK, "x"), registry);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_TRUE(out["budget_ms"].isNull());
    EXPECT_FALSE(out["over_budget"].asBool());
    EXPECT_EQ(out["size"].asString(), "");
}

TEST(CowDebugSections, HealthSectionEmptySourceReportsUnknown)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(HealthSource{}, registry);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_DOUBLE_EQ(out["step_ms"].asDouble(), 0.0);
    EXPECT_TRUE(out["budget_ms"].isNull());
    EXPECT_EQ(out["state"].asString(), "unknown");
    EXPECT_EQ(out["size"].asString(), "");
}

TEST(CowDebugSections, HealthSectionRendersContributedRowsInOrderWithValues)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(HealthSource{}, registry);
    ASSERT_TRUE(registry.Register(section));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("ownerA", "r1", "Row one")));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("ownerB", "r2", "Row two")));
    section.SetRowValue(StringCRC("ownerA"), StringCRC("r1"), "1.5 ms");
    section.SetRowValue(StringCRC("ownerB"), StringCRC("r2"), "9 ms");

    Json::Value out;
    section.GetJSONState(out);
    ASSERT_EQ(out["rows"].size(), 2u);
    EXPECT_EQ(out["rows"][0u]["owner"].asString(), std::string(StringCRC("ownerA").AsChar()));
    EXPECT_EQ(out["rows"][0u]["id"].asString(), std::string(StringCRC("r1").AsChar()));
    EXPECT_EQ(out["rows"][0u]["label"].asString(), "Row one");
    EXPECT_EQ(out["rows"][0u]["value"].asString(), "1.5 ms");
    EXPECT_EQ(out["rows"][1u]["label"].asString(), "Row two");
    EXPECT_EQ(out["rows"][1u]["value"].asString(), "9 ms");
}

TEST(CowDebugSections, HealthSectionContributionWithoutValueHasEmptyValue)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(HealthSource{}, registry);
    ASSERT_TRUE(registry.Register(section));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("o", "r", "Lbl")));
    Json::Value out;
    section.GetJSONState(out);
    ASSERT_EQ(out["rows"].size(), 1u);
    EXPECT_EQ(out["rows"][0u]["value"].asString(), "");
}

TEST(CowDebugSections, HealthSectionSkipsOverlayContributions)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(HealthSource{}, registry);
    ASSERT_TRUE(registry.Register(section));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("o", "ov", "Overlay", ContributionKind::kOverlay)));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("o", "row", "Row")));
    Json::Value out;
    section.GetJSONState(out);
    ASSERT_EQ(out["rows"].size(), 1u);
    EXPECT_EQ(out["rows"][0u]["label"].asString(), "Row");
}

TEST(CowDebugSections, HealthSectionRowDisappearsWhenOwnerContributionsRemoved)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(HealthSource{}, registry);
    ASSERT_TRUE(registry.Register(section));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("o", "r", "Mine")));
    EXPECT_EQ(registry.RemoveContributions(StringCRC("o")), 1);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_EQ(out["rows"].size(), 0u);
}

TEST(CowDebugSections, HealthSectionSetRowValueOverwritesAndRemoveRowValuesIsPerOwner)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(HealthSource{}, registry);
    ASSERT_TRUE(registry.Register(section));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("a", "r", "A")));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("b", "r", "B")));
    section.SetRowValue(StringCRC("a"), StringCRC("r"), "old");
    section.SetRowValue(StringCRC("a"), StringCRC("r"), "new");
    section.SetRowValue(StringCRC("b"), StringCRC("r"), "keep");
    section.RemoveRowValues(StringCRC("a"));
    Json::Value out;
    section.GetJSONState(out);
    ASSERT_EQ(out["rows"].size(), 2u);
    EXPECT_EQ(out["rows"][0u]["value"].asString(), "");
    EXPECT_EQ(out["rows"][1u]["value"].asString(), "keep");
}

TEST(CowDebugSections, HealthSectionSameIdDifferentOwnersKeepSeparateValues)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(HealthSource{}, registry);
    ASSERT_TRUE(registry.Register(section));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("a", "r", "A")));
    ASSERT_TRUE(registry.Contribute(StringCRC("health"), Row("b", "r", "B")));
    section.SetRowValue(StringCRC("a"), StringCRC("r"), "va");
    section.SetRowValue(StringCRC("b"), StringCRC("r"), "vb");
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_EQ(out["rows"][0u]["value"].asString(), "va");
    EXPECT_EQ(out["rows"][1u]["value"].asString(), "vb");
}

TEST(CowDebugSections, HealthSectionOnCommandChangesNothing)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    HealthSection section(MakeSource(4.5, 10.0, "Small", HealthStatus::kOK, "x"), registry);
    Json::Value before;
    section.GetJSONState(before);
    section.OnCommand(StringCRC("anything"), Json::Value(Json::objectValue));
    Json::Value after;
    section.GetJSONState(after);
    EXPECT_EQ(before, after);
}

TEST(CowDebugSections, HealthSectionReflectsLiveSourceChanges)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    double step = 1.0;
    HealthSource s;
    s.stepMs = [&step]() { return step; };
    s.budgetMs = []() { return 5.0; };
    HealthSection section(s, registry);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_FALSE(out["over_budget"].asBool());
    step = 6.0;
    section.GetJSONState(out);
    EXPECT_DOUBLE_EQ(out["step_ms"].asDouble(), 6.0);
    EXPECT_TRUE(out["over_budget"].asBool());
}

#endif // DIA_DEBUG
