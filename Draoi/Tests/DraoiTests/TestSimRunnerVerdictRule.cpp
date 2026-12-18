// SimRunner runner core: VerdictRule::Derive (AC 11, 12).
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/VerdictRule.h>

#include <initializer_list>

using namespace Draoi::HexWorld::SimRunner;
using Dia::Core::Containers::DynamicArray;

namespace
{
    struct Spec { CheckKind kind; CheckState state; };

    Verdict Derive(std::initializer_list<Spec> specs, unsigned int worldFailures = 0)
    {
        DynamicArray<CheckResult> results;
        results.Reserve(8);
        for (const Spec& s : specs)
        {
            CheckResult r;
            r.kind = s.kind;
            r.state = s.state;
            results.Add(r);
        }
        return VerdictRule::Derive(results, worldFailures);
    }

    constexpr CheckKind H = CheckKind::Hard;
    constexpr CheckKind D = CheckKind::Default;
}

TEST(SimRunnerVerdictRule, AllPassIsPass)
{
    EXPECT_EQ(Derive({{H, CheckState::Pass}, {D, CheckState::Pass}}), Verdict::Pass);
}

TEST(SimRunnerVerdictRule, EmptyResultsIsPass)
{
    EXPECT_EQ(Derive({}), Verdict::Pass);
}

TEST(SimRunnerVerdictRule, OneHardFailIsHardFail)
{
    EXPECT_EQ(Derive({{H, CheckState::Pass}, {H, CheckState::Fail}, {D, CheckState::Pass}}), Verdict::HardFail);
}

TEST(SimRunnerVerdictRule, OnlyMagnitudeMissIsMagnitudeMisses)
{
    EXPECT_EQ(Derive({{H, CheckState::Pass}, {D, CheckState::MagnitudeMiss}}), Verdict::MagnitudeMisses);
}

TEST(SimRunnerVerdictRule, InvalidWorldCheckIsInvalidWorld)
{
    EXPECT_EQ(Derive({{H, CheckState::Pass}, {H, CheckState::InvalidWorld}}), Verdict::InvalidWorld);
}

TEST(SimRunnerVerdictRule, PendingIsIncomplete)
{
    EXPECT_EQ(Derive({{H, CheckState::Pass}, {D, CheckState::Pending}}), Verdict::Incomplete);
}

TEST(SimRunnerVerdictRule, WorldFailureAloneIsInvalidWorld)
{
    EXPECT_EQ(Derive({{H, CheckState::Pass}}, 1), Verdict::InvalidWorld);
    EXPECT_EQ(Derive({}, 2), Verdict::InvalidWorld);
}

TEST(SimRunnerVerdictRule, PrecedenceInvalidWorldBeatsHardFail)
{
    EXPECT_EQ(Derive({{H, CheckState::Fail}, {H, CheckState::InvalidWorld}}), Verdict::InvalidWorld);
    EXPECT_EQ(Derive({{H, CheckState::Fail}}, 1), Verdict::InvalidWorld);
}

TEST(SimRunnerVerdictRule, PrecedenceHardFailBeatsIncompleteAndMisses)
{
    EXPECT_EQ(Derive({{H, CheckState::Fail}, {D, CheckState::Pending}, {D, CheckState::MagnitudeMiss}}), Verdict::HardFail);
}

TEST(SimRunnerVerdictRule, PrecedenceIncompleteBeatsMisses)
{
    EXPECT_EQ(Derive({{D, CheckState::MagnitudeMiss}, {H, CheckState::Pending}}), Verdict::Incomplete);
}

TEST(SimRunnerVerdictRule, DefaultCheckInFailStateCountsAsAMissNotAHardFail)
{
    EXPECT_EQ(Derive({{D, CheckState::Fail}}), Verdict::MagnitudeMisses);
}

TEST(SimRunnerVerdictRule, CancelledIsNeverDerived)
{
    const CheckState states[] = {CheckState::Pass, CheckState::Fail, CheckState::MagnitudeMiss, CheckState::Pending, CheckState::InvalidWorld};
    for (CheckState a : states)
        for (CheckState b : states)
            for (CheckKind k : {H, D})
                for (unsigned int wf = 0; wf < 2; ++wf)
                    EXPECT_NE(Derive({{k, a}, {k, b}}, wf), Verdict::Cancelled);
}
