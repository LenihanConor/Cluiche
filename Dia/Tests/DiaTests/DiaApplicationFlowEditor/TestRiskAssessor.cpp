#include <gtest/gtest.h>
#include <DiaApplicationFlowEditor/V2/RiskAssessor.h>
#include <DiaApplicationFlowEditor/V2/Commands/PUCommands.h>
#include <DiaApplicationFlowEditor/V2/Commands/ModuleCommands.h>
#include <DiaApplicationFlowEditor/V2/Commands/StreamCommands.h>
#include <DiaApplicationFlowEditor/V2/Commands/StageCommands.h>
#include <DiaApplicationFlowEditor/V2/ManifestEditorState.h>

using namespace Dia::ApplicationFlow::Editor;
using namespace Dia::Core;

namespace
{
    ManifestEditorState MakeEmptyState()
    {
        ManifestEditorState state{};
        return state;
    }
} // anonymous namespace

// RemovePU

TEST(RiskAssessor, RemovePU_LiveConnected_HasRisk)
{
    RemovePUCommand cmd(StringCRC("TestPU"));
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, true);
    EXPECT_TRUE(report.HasRisk());
    EXPECT_EQ(report.condition, RiskCondition::RemovePU);
}

TEST(RiskAssessor, RemovePU_NotLive_NoRisk)
{
    RemovePUCommand cmd(StringCRC("TestPU"));
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, false);
    EXPECT_FALSE(report.HasRisk());
}

// RemoveModule

TEST(RiskAssessor, RemoveModule_LiveConnected_HasRisk)
{
    RemoveModuleCommand cmd(StringCRC("PU"), StringCRC("Mod"));
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, true);
    EXPECT_TRUE(report.HasRisk());
    EXPECT_EQ(report.condition, RiskCondition::RemoveModule);
}

TEST(RiskAssessor, RemoveModule_NotLive_NoRisk)
{
    RemoveModuleCommand cmd(StringCRC("PU"), StringCRC("Mod"));
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, false);
    EXPECT_FALSE(report.HasRisk());
}

// ChangeStreamCapacity

TEST(RiskAssessor, ChangeStreamCapacity_LiveConnected_HasRisk)
{
    SetStreamCapacityCommand cmd(StringCRC("Stream"), 32u);
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, true);
    EXPECT_TRUE(report.HasRisk());
    EXPECT_EQ(report.condition, RiskCondition::ChangeStreamCapacity);
}

TEST(RiskAssessor, ChangeStreamCapacity_NotLive_NoRisk)
{
    SetStreamCapacityCommand cmd(StringCRC("Stream"), 32u);
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, false);
    EXPECT_FALSE(report.HasRisk());
}

// ChangeStreamMaxReaders

TEST(RiskAssessor, ChangeStreamMaxReaders_LiveConnected_HasRisk)
{
    SetStreamMaxReadersCommand cmd(StringCRC("Stream"), 4u);
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, true);
    EXPECT_TRUE(report.HasRisk());
    EXPECT_EQ(report.condition, RiskCondition::ChangeStreamMaxReaders);
}

TEST(RiskAssessor, ChangeStreamMaxReaders_NotLive_NoRisk)
{
    SetStreamMaxReadersCommand cmd(StringCRC("Stream"), 4u);
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, false);
    EXPECT_FALSE(report.HasRisk());
}

// ChangeFrequency

TEST(RiskAssessor, ChangeFrequency_LiveConnected_HasRisk)
{
    SetPUFrequencyCommand cmd(StringCRC("TestPU"), 60.0f);
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, true);
    EXPECT_TRUE(report.HasRisk());
    EXPECT_EQ(report.condition, RiskCondition::ChangeFrequency);
}

TEST(RiskAssessor, ChangeFrequency_NotLive_NoRisk)
{
    SetPUFrequencyCommand cmd(StringCRC("TestPU"), 60.0f);
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, false);
    EXPECT_FALSE(report.HasRisk());
}

// RemoveStage

TEST(RiskAssessor, RemoveStage_LiveConnected_HasRisk)
{
    RemoveStageCommand cmd(StringCRC("Stage1"));
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, true);
    EXPECT_TRUE(report.HasRisk());
    EXPECT_EQ(report.condition, RiskCondition::RemoveStage);
}

TEST(RiskAssessor, RemoveStage_NotLive_NoRisk)
{
    RemoveStageCommand cmd(StringCRC("Stage1"));
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, false);
    EXPECT_FALSE(report.HasRisk());
}

// Safe command live — AddPU is not a risky operation

TEST(RiskAssessor, SafeCommand_LiveConnected_NoRisk)
{
    AddPUCommand cmd(StringCRC("NewPU"));
    ManifestEditorState state = MakeEmptyState();
    RiskReport report = RiskAssessor::Assess(cmd, state, true);
    EXPECT_FALSE(report.HasRisk());
}

// AssessType - string-keyed entry point, same table as Assess

TEST(RiskAssessor, AssessType_SixRiskyConditions_Live)
{
    struct Row { const char* type; RiskCondition cond; };
    const Row rows[] = {
        { "RemovePU",             RiskCondition::RemovePU },
        { "RemoveModule",         RiskCondition::RemoveModule },
        { "SetStreamCapacity",    RiskCondition::ChangeStreamCapacity },
        { "SetStreamMaxReaders",  RiskCondition::ChangeStreamMaxReaders },
        { "SetPUFrequency",       RiskCondition::ChangeFrequency },
        { "RemoveStage",          RiskCondition::RemoveStage },
    };
    for (const Row& r : rows)
    {
        RiskReport report = RiskAssessor::AssessType(r.type, true);
        EXPECT_TRUE(report.HasRisk()) << r.type;
        EXPECT_EQ(report.condition, r.cond) << r.type;
        EXPECT_NE(report.description[0], '\0') << r.type;
    }
}

TEST(RiskAssessor, AssessType_NotLive_NoRisk)
{
    EXPECT_FALSE(RiskAssessor::AssessType("RemovePU", false).HasRisk());
    EXPECT_FALSE(RiskAssessor::AssessType("RemoveStage", false).HasRisk());
}

TEST(RiskAssessor, AssessType_SafeOrNullType_NoRisk)
{
    EXPECT_FALSE(RiskAssessor::AssessType("AddModule", true).HasRisk());
    EXPECT_FALSE(RiskAssessor::AssessType("", true).HasRisk());
    EXPECT_FALSE(RiskAssessor::AssessType(nullptr, true).HasRisk());
}

TEST(RiskAssessor, AssessType_MatchesAssessDescription)
{
    RemovePUCommand cmd(StringCRC("TestPU"));
    ManifestEditorState state = MakeEmptyState();
    RiskReport a = RiskAssessor::Assess(cmd, state, true);
    RiskReport b = RiskAssessor::AssessType("RemovePU", true);
    EXPECT_STREQ(a.description, b.description);
}
