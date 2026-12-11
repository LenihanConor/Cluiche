// SimRunner runner core: RunPlan validation (AC 1) and CheckRegistry.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/CheckRegistry.h>
#include <DraoiHexWorldSimRunner/RunPlan.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedCheck.h>

#include <cstring>
#include <string>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Testing;
using Dia::Core::StringCRC;

namespace
{
    RunSpec MakeRun(const char* id, const char* world = "w1")
    {
        RunSpec r;
        r.id.SetText(id);
        r.world = StringCRC(world);
        r.weeks = 3;
        return r;
    }

    void Feed(RunSpec& r, const char* check, const char* comparisonOf = nullptr)
    {
        RunFeed f;
        f.check = StringCRC(check);
        if (comparisonOf != nullptr)
        {
            f.hasComparison = true;
            f.comparisonOf.SetText(comparisonOf);
        }
        r.feeds.Add(f);
    }

    bool Mentions(const PlanError& e, const char* text) { return std::strstr(e.message.AsCStr(), text) != nullptr; }
}

// ---- CheckRegistry ----

TEST(SimRunnerRunPlan, RegistryAddsInOrderAndFindsById)
{
    ScriptedCheck a("chk.a"), b("chk.b");
    CheckRegistry reg;
    EXPECT_TRUE(reg.Add(a));
    EXPECT_TRUE(reg.Add(b));
    ASSERT_EQ(reg.Count(), 2u);
    EXPECT_EQ(&reg.At(0), &a);
    EXPECT_EQ(&reg.At(1), &b);
    EXPECT_EQ(reg.Find(StringCRC("chk.b")), &b);
    EXPECT_EQ(reg.Find(StringCRC("chk.zzz")), nullptr);
}

TEST(SimRunnerRunPlan, RegistryRejectsDuplicateIdAndKeepsFirst)
{
    ScriptedCheck a("chk.a"), dup("chk.a");
    CheckRegistry reg;
    EXPECT_TRUE(reg.Add(a));
    EXPECT_FALSE(reg.Add(dup));
    EXPECT_EQ(reg.Count(), 1u);
    EXPECT_EQ(reg.Find(StringCRC("chk.a")), &a);
}

TEST(SimRunnerRunPlan, RegistryNameOfReturnsTheCheckName)
{
    ScriptedCheck a("chk.alpha");
    CheckRegistry reg;
    reg.Add(a);
    Dia::Core::Containers::String128 name;
    EXPECT_TRUE(reg.NameOf(StringCRC("chk.alpha"), name));
    EXPECT_STREQ(name.AsCStr(), "chk.alpha");
    EXPECT_FALSE(reg.NameOf(StringCRC("chk.none"), name));

    const NameLookup lookup = reg.AsNameLookup();
    ASSERT_NE(lookup.nameOf, nullptr);
    Dia::Core::Containers::String128 viaLookup;
    EXPECT_TRUE(lookup.nameOf(lookup.context, StringCRC("chk.alpha"), viaLookup));
    EXPECT_STREQ(viaLookup.AsCStr(), "chk.alpha");
}

// ---- RunPlan validation (AC 1) ----

TEST(SimRunnerRunPlan, ValidPlanPasses)
{
    ScriptedCheck a("chk.a"), b("chk.b");
    CheckRegistry reg;
    reg.Add(a);
    reg.Add(b);
    RunPlan plan;
    RunSpec r1 = MakeRun("base-a");
    Feed(r1, "chk.a");
    RunSpec r2 = MakeRun("base-b");
    Feed(r2, "chk.b", "base-a");
    plan.AddRun(r1);
    plan.AddRun(r2);
    PlanError err;
    EXPECT_TRUE(plan.Validate(reg, err)) << err.message.AsCStr();
}

TEST(SimRunnerRunPlan, DuplicateRunIdIsRejectedByName)
{
    ScriptedCheck a("chk.a");
    CheckRegistry reg;
    reg.Add(a);
    RunPlan plan;
    RunSpec r1 = MakeRun("dup");
    Feed(r1, "chk.a");
    plan.AddRun(r1);
    plan.AddRun(MakeRun("dup"));
    PlanError err;
    EXPECT_FALSE(plan.Validate(reg, err));
    EXPECT_TRUE(Mentions(err, "dup")) << err.message.AsCStr();
}

TEST(SimRunnerRunPlan, UnknownFeedCheckIsRejectedByName)
{
    ScriptedCheck a("chk.a");
    CheckRegistry reg;
    reg.Add(a);
    RunPlan plan;
    RunSpec r1 = MakeRun("r1");
    Feed(r1, "chk.a");
    Feed(r1, "chk.ghost");
    plan.AddRun(r1);
    PlanError err;
    EXPECT_FALSE(plan.Validate(reg, err));
    EXPECT_TRUE(Mentions(err, "chk.ghost")) << err.message.AsCStr();
}

TEST(SimRunnerRunPlan, UnknownComparisonRunIsRejectedByName)
{
    ScriptedCheck a("chk.a");
    CheckRegistry reg;
    reg.Add(a);
    RunPlan plan;
    RunSpec r1 = MakeRun("r1");
    Feed(r1, "chk.a", "no-such-run");
    plan.AddRun(r1);
    PlanError err;
    EXPECT_FALSE(plan.Validate(reg, err));
    EXPECT_TRUE(Mentions(err, "no-such-run")) << err.message.AsCStr();
}

TEST(SimRunnerRunPlan, RegisteredCheckFedByNoRunIsRejectedByName)
{
    ScriptedCheck a("chk.a"), orphan("chk.orphan");
    CheckRegistry reg;
    reg.Add(a);
    reg.Add(orphan);
    RunPlan plan;
    RunSpec r1 = MakeRun("r1");
    Feed(r1, "chk.a");
    plan.AddRun(r1);
    PlanError err;
    EXPECT_FALSE(plan.Validate(reg, err));
    EXPECT_TRUE(Mentions(err, "chk.orphan")) << err.message.AsCStr();
}

TEST(SimRunnerRunPlan, EveryProblemIsListedNotJustTheFirst)
{
    ScriptedCheck a("chk.a"), orphan("chk.orphan");
    CheckRegistry reg;
    reg.Add(a);
    reg.Add(orphan);
    RunPlan plan;
    RunSpec r1 = MakeRun("dup");
    Feed(r1, "chk.ghost");
    plan.AddRun(r1);
    plan.AddRun(MakeRun("dup"));
    PlanError err;
    EXPECT_FALSE(plan.Validate(reg, err));
    EXPECT_TRUE(Mentions(err, "dup"));
    EXPECT_TRUE(Mentions(err, "chk.ghost"));
    EXPECT_TRUE(Mentions(err, "chk.orphan"));
}

TEST(SimRunnerRunPlan, FindRunReturnsIndexOrMinusOne)
{
    RunPlan plan;
    plan.AddRun(MakeRun("first"));
    plan.AddRun(MakeRun("second"));
    EXPECT_EQ(plan.FindRun("first"), 0);
    EXPECT_EQ(plan.FindRun("second"), 1);
    EXPECT_EQ(plan.FindRun("third"), -1);
}

TEST(SimRunnerRunPlan, TraceLessRunThatFeedsChecksIsRejected)
{
    ScriptedCheck a("chk.a");
    CheckRegistry reg;
    reg.Add(a);
    RunPlan plan;
    RunSpec r1 = MakeRun("perf");
    r1.recordTrace = false;
    Feed(r1, "chk.a");
    plan.AddRun(r1);
    PlanError err;
    EXPECT_FALSE(plan.Validate(reg, err));
    EXPECT_TRUE(Mentions(err, "perf")) << err.message.AsCStr();
}

TEST(SimRunnerRunPlan, ComparisonAgainstATraceLessRunIsRejected)
{
    ScriptedCheck a("chk.a");
    CheckRegistry reg;
    reg.Add(a);
    RunPlan plan;
    RunSpec perf = MakeRun("perf");
    perf.recordTrace = false;
    RunSpec r1 = MakeRun("r1");
    Feed(r1, "chk.a", "perf");
    plan.AddRun(perf);
    plan.AddRun(r1);
    PlanError err;
    EXPECT_FALSE(plan.Validate(reg, err));
    EXPECT_TRUE(Mentions(err, "perf")) << err.message.AsCStr();
}

TEST(SimRunnerRunPlan, RunComparedWithItselfIsRejected)
{
    ScriptedCheck a("chk.a");
    CheckRegistry reg;
    reg.Add(a);
    RunPlan plan;
    RunSpec r1 = MakeRun("self");
    Feed(r1, "chk.a", "self");
    plan.AddRun(r1);
    PlanError err;
    EXPECT_FALSE(plan.Validate(reg, err));
    EXPECT_TRUE(Mentions(err, "self")) << err.message.AsCStr();
}

TEST(SimRunnerRunPlan, PlanDataIsStoredAsStated)
{
    RunPlan plan;
    RunSpec r = MakeRun("r1");
    SimParam p;
    p.key = StringCRC("offset");
    p.number = 2.5;
    r.params.Add(p);
    SetupCommand cmd;
    cmd.week = 4;
    cmd.name = StringCRC("storm");
    r.setup.Add(cmd);
    r.executor = ExecutorKind::ReverseOrder7;
    plan.AddRun(r);
    ASSERT_EQ(plan.runs.Size(), 1u);
    EXPECT_EQ(plan.runs[0].params[0].number, 2.5);
    EXPECT_EQ(plan.runs[0].setup[0].week, 4u);
    EXPECT_EQ(plan.runs[0].executor, ExecutorKind::ReverseOrder7);
    EXPECT_EQ(plan.runs[0].weeks, 3u);
}
