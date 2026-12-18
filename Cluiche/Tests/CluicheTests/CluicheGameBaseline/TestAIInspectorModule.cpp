#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <Modules/AIInspectorModule.h>
#include <Modules/AIBudgetModule.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaEntity/Domain.h>
#include <DiaEntity/ComponentPool.h>
#include <DiaUtilityAI/UtilitySetComponent.h>
#include <DiaRules/RuleSetComponent.h>
#include <DiaHTN/HTNPlannerComponent.h>
#include <DiaHTN/HTNDomain.h>
#include <DiaHTN/OperatorRegistry.h>
#include <DiaCondition/ConditionRegistry.h>
#include <DiaCore/Json/external/json/json.h>

#include <memory>
#include <string>

// ---------------------------------------------------------------------------
// Testable subclass exposing protected ring-buffer state and PushBudget.
// Bypasses DoStart() — no Module framework wiring needed.
// ---------------------------------------------------------------------------

class AIInspectorModuleTestable : public Cluiche::AppFlow::AIInspectorModule
{
public:
    explicit AIInspectorModuleTestable(const char* id = "TestAIInspector")
        : AIInspectorModule(Dia::Core::StringCRC(id))
    {}

    void SetBudgetModule(Dia::AIBudget::AIBudgetModule* mod) { mBudgetModule = mod; }

    int   GetHistoryCount() const { return mBudgetHistoryCount; }
    int   GetHistoryHead()  const { return mBudgetHistoryHead; }
    float GetAccSec()       const { return mBudgetAccSec; }

    const BudgetFrame& GetHistoryEntry(int logicalIdx) const
    {
        const int count   = mBudgetHistoryCount;
        const int head    = mBudgetHistoryHead;
        const int physIdx = (head - count + logicalIdx + kBudgetHistoryDepth) % kBudgetHistoryDepth;
        return mBudgetHistory[physIdx];
    }

    using AIInspectorModule::PushBudget;
    using AIInspectorModule::BuildBudgetPayload;
    using AIInspectorModule::BuildUtilityPayload;
    using AIInspectorModule::BuildRulesPayload;
    using AIInspectorModule::BuildHTNPayload;
    using AIInspectorModule::ResetHTNHistory;
    void SetFrame(unsigned long long f) { mFrameCounter = f; }
};

// Minimal stand-in for AIBudgetModule — exposes only Configure so tests can
// set budgetMs without ever touching the scheduler or calling DoUpdate.
class AIBudgetModuleStub : public Dia::AIBudget::AIBudgetModule
{
public:
    void Configure(const char* json) { OnConfigure(json); }
};

// ===========================================================================
// DiaAIInspectorModule_Budget — ring buffer and periodic push logic
//
// All objects are heap-allocated (Module subclasses carry large inline state).
// DoUpdate() and GetScheduler().Register() are NOT called in this TU —
// those paths are covered by TestAIBudgetModule.cpp.
// PushBudget reads GetLastResult() (zero-initialized) and GetBudgetMs()
// (set via Configure), both safe to call without DoStart() or DoUpdate().
// ===========================================================================

TEST(DiaAIInspectorModule_Budget, Construct_NoCrash)
{
    auto mod = std::make_unique<AIInspectorModuleTestable>();
    EXPECT_EQ(mod->GetHistoryCount(), 0);
}

TEST(DiaAIInspectorModule_Budget, NullBudgetModule_PushBudget_NoStateChange)
{
    auto mod = std::make_unique<AIInspectorModuleTestable>();
    mod->PushBudget(0.016f);
    EXPECT_EQ(mod->GetHistoryCount(), 0);
    EXPECT_EQ(mod->GetHistoryHead(),  0);
}

TEST(DiaAIInspectorModule_Budget, SinglePush_HistoryCountIsOne)
{
    auto mod       = std::make_unique<AIInspectorModuleTestable>();
    auto budgetMod = std::make_unique<AIBudgetModuleStub>();
    mod->SetBudgetModule(budgetMod.get());
    mod->PushBudget(0.016f);
    EXPECT_EQ(mod->GetHistoryCount(), 1);
}

TEST(DiaAIInspectorModule_Budget, NFrames_HistoryCountGrowsToDepth)
{
    auto mod       = std::make_unique<AIInspectorModuleTestable>();
    auto budgetMod = std::make_unique<AIBudgetModuleStub>();
    mod->SetBudgetModule(budgetMod.get());

    for (int i = 0; i < 30; ++i)
        mod->PushBudget(0.016f);
    EXPECT_EQ(mod->GetHistoryCount(), 30);

    for (int i = 0; i < 40; ++i)
        mod->PushBudget(0.016f);
    EXPECT_EQ(mod->GetHistoryCount(), 60);
}

TEST(DiaAIInspectorModule_Budget, WrapAt60_CountRemainsAtDepth_HeadAdvances)
{
    auto mod       = std::make_unique<AIInspectorModuleTestable>();
    auto budgetMod = std::make_unique<AIBudgetModuleStub>();
    mod->SetBudgetModule(budgetMod.get());

    for (int i = 0; i < 60; ++i)
        mod->PushBudget(0.016f);

    int headBefore = mod->GetHistoryHead();
    mod->PushBudget(0.016f);

    EXPECT_EQ(mod->GetHistoryCount(), 60);
    EXPECT_EQ(mod->GetHistoryHead(), (headBefore + 1) % 60);
}

TEST(DiaAIInspectorModule_Budget, Periodic_NoEmitBeforeOneSec_Accumulates)
{
    auto mod       = std::make_unique<AIInspectorModuleTestable>();
    auto budgetMod = std::make_unique<AIBudgetModuleStub>();
    mod->SetBudgetModule(budgetMod.get());

    for (int i = 0; i < 30; ++i)
        mod->PushBudget(0.016f);

    EXPECT_NEAR(mod->GetAccSec(), 0.48f, 0.01f);
    EXPECT_EQ(mod->GetHistoryCount(), 30);
}

TEST(DiaAIInspectorModule_Budget, Periodic_AfterOneSec_AccumDecremented)
{
    auto mod       = std::make_unique<AIInspectorModuleTestable>();
    auto budgetMod = std::make_unique<AIBudgetModuleStub>();
    mod->SetBudgetModule(budgetMod.get());

    for (int i = 0; i < 63; ++i)
        mod->PushBudget(0.016f);

    EXPECT_NEAR(mod->GetAccSec(), 63 * 0.016f - 1.0f, 0.005f);
}

TEST(DiaAIInspectorModule_Budget, OldestFirst_LogicalIndex0HasSmallestFrameIndex)
{
    auto mod       = std::make_unique<AIInspectorModuleTestable>();
    auto budgetMod = std::make_unique<AIBudgetModuleStub>();
    mod->SetBudgetModule(budgetMod.get());

    for (int i = 0; i < 70; ++i)
        mod->PushBudget(0.016f);

    ASSERT_EQ(mod->GetHistoryCount(), 60);
    for (int i = 0; i < 59; ++i)
        EXPECT_LT(mod->GetHistoryEntry(i).frameIndex, mod->GetHistoryEntry(i + 1).frameIndex);
}

TEST(DiaAIInspectorModule_Budget, FrameFields_BudgetMsFromConfigure)
{
    auto mod       = std::make_unique<AIInspectorModuleTestable>();
    auto budgetMod = std::make_unique<AIBudgetModuleStub>();
    budgetMod->Configure("{\"budgetUs\":2000}");
    mod->SetBudgetModule(budgetMod.get());
    mod->PushBudget(0.016f);

    ASSERT_EQ(mod->GetHistoryCount(), 1);
    const auto& frame = mod->GetHistoryEntry(0);

    // GetLastResult() is zero-initialized (DoUpdate not called).
    EXPECT_EQ(frame.systemsRun,      0);
    EXPECT_EQ(frame.systemsDeferred, 0);
    EXPECT_FLOAT_EQ(frame.budgetMs,  2.0f);
}

TEST(DiaAIInspectorModule_Topics, MatchEditorPluginSubscriptions)
{
    EXPECT_EQ(Cluiche::AppFlow::AIInspectorModule::kBudgetTopic,  Dia::Core::StringCRC("ai_budget.state"));
    EXPECT_EQ(Cluiche::AppFlow::AIInspectorModule::kUtilityTopic, Dia::Core::StringCRC("utility_ai.state"));
    EXPECT_EQ(Cluiche::AppFlow::AIInspectorModule::kRulesTopic,   Dia::Core::StringCRC("rules.state"));
    EXPECT_EQ(Cluiche::AppFlow::AIInspectorModule::kHTNTopic,     Dia::Core::StringCRC("htn.state"));
}

TEST(DiaAIInspectorModule_Budget, Payload_FollowsSpecShape)
{
    auto mod       = std::make_unique<AIInspectorModuleTestable>();
    auto budgetMod = std::make_unique<AIBudgetModuleStub>();
    budgetMod->Configure("{\"budgetUs\":2000}");
    mod->SetBudgetModule(budgetMod.get());
    mod->PushBudget(0.016f);
    mod->PushBudget(0.016f);

    const Json::Value p = mod->BuildBudgetPayload();
    EXPECT_TRUE(p.isMember("frame"));
    EXPECT_EQ(p["budget_us"].asInt(), 2000);
    EXPECT_EQ(p["used_us"].asInt(), 0);
    EXPECT_EQ(p["systems_run"].asInt(), 0);
    EXPECT_EQ(p["systems_deferred"].asInt(), 0);
    EXPECT_FALSE(p.isMember("frames"));
    EXPECT_FALSE(p.isMember("budgetMs"));
    ASSERT_TRUE(p["history"].isArray());
    ASSERT_EQ(p["history"].size(), 2u);
    EXPECT_TRUE(p["history"][0].isMember("frame"));
    EXPECT_TRUE(p["history"][0].isMember("used_us"));
    EXPECT_TRUE(p["history"][0].isMember("systems_run"));
    EXPECT_TRUE(p["history"][0].isMember("systems_deferred"));
}

// ===========================================================================
// Debug-name table — CRC -> readable id for payloads
// ===========================================================================

using Cluiche::AppFlow::AIInspectorModule;

TEST(DiaAIInspectorModule_Names, Registered_ResolvesToName)
{
    AIInspectorModule::ClearDebugNames();
    AIInspectorModule::RegisterDebugName(Dia::Core::StringCRC("Attack"), "Attack");
    EXPECT_EQ(AIInspectorModule::ResolveName(Dia::Core::StringCRC("Attack")), "Attack");
}

TEST(DiaAIInspectorModule_Names, Unregistered_FallsBackToUpperHex)
{
    AIInspectorModule::ClearDebugNames();
    const Dia::Core::StringCRC crc("NeverRegistered");
    char expected[16];
    std::snprintf(expected, sizeof(expected), "0x%08X", crc.Value());
    EXPECT_EQ(AIInspectorModule::ResolveName(crc), std::string(expected));
    EXPECT_EQ(AIInspectorModule::ResolveName(crc).size(), 10u);
}

TEST(DiaAIInspectorModule_Names, ReRegister_Overwrites_Clear_Removes)
{
    AIInspectorModule::ClearDebugNames();
    const Dia::Core::StringCRC crc("Flee");
    AIInspectorModule::RegisterDebugName(crc, "A");
    AIInspectorModule::RegisterDebugName(crc, "B");
    EXPECT_EQ(AIInspectorModule::ResolveName(crc), "B");
    AIInspectorModule::ClearDebugNames();
    EXPECT_EQ(AIInspectorModule::ResolveName(crc).rfind("0x", 0), 0u);
}

TEST(DiaAIInspectorModule_Names, NullName_Ignored)
{
    AIInspectorModule::ClearDebugNames();
    const Dia::Core::StringCRC crc("NullNamed");
    AIInspectorModule::RegisterDebugName(crc, nullptr);
    EXPECT_EQ(AIInspectorModule::ResolveName(crc).rfind("0x", 0), 0u);
}

// ===========================================================================
// Entity payloads — utility / rules / HTN over a real Domain
// ===========================================================================

namespace
{
    struct AIWorld
    {
        Dia::Entity::Domain domain;
        float                             health = 20.0f;
        Dia::Condition::ConditionRegistry conditions{&health};
        Dia::Rules::RuleActionRegistry    actions;

        AIWorld()
        {
            domain.RegisterPool(new Dia::Entity::ComponentPool<Dia::UtilityAI::UtilitySetComponent>(
                Dia::UtilityAI::UtilitySetComponent::kTypeId));
            domain.RegisterPool(new Dia::Entity::ComponentPool<Dia::Rules::RuleSetComponent>(
                Dia::Rules::RuleSetComponent::kTypeId));
            domain.RegisterPool(new Dia::Entity::ComponentPool<Dia::HTN::HTNPlannerComponent>(
                Dia::HTN::HTNPlannerComponent::kTypeId));
            domain.EndOfFrame();

            conditions.RegisterFloat(Dia::Core::StringCRC("self"), Dia::Core::StringCRC("health"),
                [](void* d) { return *static_cast<float*>(d); });
            actions.Register(Dia::Core::StringCRC("CallForHelp"), [](void*) {});
            actions.Register(Dia::Core::StringCRC("Rest"),        [](void*) {});
            actions.Register(Dia::Core::StringCRC("Flee"),        [](void*) {});
            actions.Register(Dia::Core::StringCRC("Attack"),      [](void*) {});
        }

        template<class T>
        T* Add(Dia::Entity::Entity e)
        {
            domain.QueueAddComponent<T>(e, Json::Value(Json::objectValue));
            domain.EndOfFrame();
            return domain.GetComponent<T>(e);
        }
    };

    Json::Value Parse(const char* json)
    {
        Json::Value v; Json::Reader().parse(json, v); return v;
    }
}

TEST(DiaAIInspectorModule_Utility, Payload_UsesNamesAndWinner)
{
    AIInspectorModule::ClearDebugNames();
    AIInspectorModule::RegisterDebugName(Dia::Core::StringCRC("Flee"),   "Flee");
    AIInspectorModule::RegisterDebugName(Dia::Core::StringCRC("Attack"), "Attack");

    AIWorld w;
    auto e    = w.domain.CreateEntity("Soldier_1");
    auto* cmp = w.Add<Dia::UtilityAI::UtilitySetComponent>(e);
    ASSERT_NE(cmp, nullptr);
    cmp->SetUtilitySet(Dia::UtilityAI::UtilitySet::LoadFromJson(Parse(R"({"actions":[
        {"id":"Attack","prerequisite":{"slot":"self","field":"health","op":">","value":50.0}},
        {"id":"Flee","scorers":[{"slot":"self","field":"health","input_min":0.0,"input_max":100.0,
            "curve":{"shape":"linear","invert":true}}]}]})")));
    cmp->SetRegistry(&w.actions);
    cmp->Evaluate(w.conditions, nullptr);

    auto mod = std::make_unique<AIInspectorModuleTestable>();
    Json::Value entities; unsigned hash = 0;
    mod->BuildUtilityPayload(w.domain, entities, hash);

    ASSERT_EQ(entities.size(), 1u);
    EXPECT_EQ(entities[0]["name"].asString(), "Soldier_1");
    EXPECT_EQ(entities[0]["winner"].asString(), "Flee");
    ASSERT_EQ(entities[0]["actions"].size(), 2u);
    EXPECT_EQ(entities[0]["actions"][0]["id"].asString(), "Attack");
    EXPECT_TRUE(entities[0]["actions"][0]["score"].isNumeric());
    EXPECT_NE(hash, 0u);
}

TEST(DiaAIInspectorModule_Utility, NoEntities_EmptyArray)
{
    AIWorld w;
    auto mod = std::make_unique<AIInspectorModuleTestable>();
    Json::Value entities; unsigned hash = 0;
    mod->BuildUtilityPayload(w.domain, entities, hash);
    EXPECT_TRUE(entities.isArray());
    EXPECT_EQ(entities.size(), 0u);
}

TEST(DiaAIInspectorModule_Rules, Payload_ListsAllRulesWithFiredFlag)
{
    AIInspectorModule::ClearDebugNames();
    AIInspectorModule::RegisterDebugName(Dia::Core::StringCRC("low_hp"),  "low_hp");
    AIInspectorModule::RegisterDebugName(Dia::Core::StringCRC("high_hp"), "high_hp");
    AIInspectorModule::RegisterDebugName(Dia::Core::StringCRC("CallForHelp"), "CallForHelp");
    AIInspectorModule::RegisterDebugName(Dia::Core::StringCRC("Rest"), "Rest");

    AIWorld w;
    auto e    = w.domain.CreateEntity("Soldier_1");
    auto* cmp = w.Add<Dia::Rules::RuleSetComponent>(e);
    ASSERT_NE(cmp, nullptr);
    cmp->SetRuleSet(Dia::Rules::RuleSet::LoadFromJson(Parse(R"({"rules":[
        {"id":"low_hp","guard":{"slot":"self","field":"health","op":"<","value":50.0},"actions":["CallForHelp"]},
        {"id":"high_hp","guard":{"slot":"self","field":"health","op":">=","value":80.0},"actions":["Rest"]}]})")));
    cmp->SetRegistry(&w.actions);
    cmp->Evaluate(w.conditions, nullptr);

    auto mod = std::make_unique<AIInspectorModuleTestable>();
    Json::Value entities; unsigned hash = 0;
    mod->BuildRulesPayload(w.domain, entities, hash);

    ASSERT_EQ(entities.size(), 1u);
    EXPECT_EQ(entities[0]["rules_fired"].asInt(), 1);
    ASSERT_EQ(entities[0]["rules"].size(), 2u);
    EXPECT_EQ(entities[0]["rules"][0]["id"].asString(), "low_hp");
    EXPECT_TRUE(entities[0]["rules"][0]["fired"].asBool());
    EXPECT_EQ(entities[0]["rules"][0]["actions"][0].asString(), "CallForHelp");
    EXPECT_EQ(entities[0]["rules"][1]["id"].asString(), "high_hp");
    EXPECT_FALSE(entities[0]["rules"][1]["fired"].asBool());
}

namespace
{
    const char* kHtnDomain = R"({"tasks":{
        "Root":{"type":"compound","methods":[
            {"id":"m","subtasks":["Move","Strike","Report"]}]},
        "Move":{"type":"primitive","operator":"MoveTo","params":["staging"]},
        "Strike":{"type":"primitive","operator":"Attack","params":["base"]},
        "Report":{"type":"primitive","operator":"ReportStatus","params":[]}}})";

    Dia::HTN::TaskResult Succeed(void*, const Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 8>&)
    { return Dia::HTN::TaskResult::kSucceeded; }

    void NameHtn()
    {
        AIInspectorModule::ClearDebugNames();
        for (const char* n : {"MoveTo", "Attack", "ReportStatus", "staging", "base"})
            AIInspectorModule::RegisterDebugName(Dia::Core::StringCRC(n), n);
    }
}

TEST(DiaAIInspectorModule_HTN, Payload_TasksCurrentTaskAndParams)
{
    NameHtn();
    AIInspectorModuleTestable::ResetHTNHistory();

    AIWorld w;
    Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
    auto domain = Dia::HTN::HTNDomain::LoadFromJson(Parse(kHtnDomain), errors);
    Dia::HTN::OperatorRegistry ops;
    ops.Register(Dia::Core::StringCRC("MoveTo"), &Succeed);
    ops.Register(Dia::Core::StringCRC("Attack"), &Succeed);
    ops.Register(Dia::Core::StringCRC("ReportStatus"), &Succeed);

    auto e    = w.domain.CreateEntity("Soldier_1");
    auto* cmp = w.Add<Dia::HTN::HTNPlannerComponent>(e);
    ASSERT_NE(cmp, nullptr);
    cmp->SetDomain(&domain);
    cmp->SetRegistry(&ops);
    cmp->SetRootTask(Dia::Core::StringCRC("Root"));
    cmp->Replan(w.conditions);
    ASSERT_TRUE(cmp->HasActivePlan());
    cmp->Tick(nullptr); // Move done -> cursor at 1

    auto mod = std::make_unique<AIInspectorModuleTestable>();
    mod->SetFrame(10);
    Json::Value entities; unsigned hash = 0;
    mod->BuildHTNPayload(w.domain, entities, hash);

    ASSERT_EQ(entities.size(), 1u);
    const Json::Value& en = entities[0];
    EXPECT_TRUE(en["has_plan"].asBool());
    EXPECT_EQ(en["task_count"].asInt(), 3);
    EXPECT_EQ(en["current_task"].asString(), "Attack");
    EXPECT_EQ(en["current_task_index"].asInt(), 1);
    ASSERT_EQ(en["tasks"].size(), 3u);
    EXPECT_EQ(en["tasks"][0]["operator"].asString(), "MoveTo");
    EXPECT_EQ(en["tasks"][0]["params"][0].asString(), "staging");
    EXPECT_TRUE(en["tasks"][0]["done"].asBool());
    EXPECT_FALSE(en["tasks"][1]["done"].asBool());
    EXPECT_FALSE(en.isMember("diverged"));
}

TEST(DiaAIInspectorModule_HTN, History_OneEntryPerPlan_NotPerAdvance)
{
    NameHtn();
    AIInspectorModuleTestable::ResetHTNHistory();

    AIWorld w;
    Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
    auto domain = Dia::HTN::HTNDomain::LoadFromJson(Parse(kHtnDomain), errors);
    Dia::HTN::OperatorRegistry ops;
    ops.Register(Dia::Core::StringCRC("MoveTo"), &Succeed);
    ops.Register(Dia::Core::StringCRC("Attack"), &Succeed);
    ops.Register(Dia::Core::StringCRC("ReportStatus"), &Succeed);
    auto e    = w.domain.CreateEntity("Soldier_1");
    auto* cmp = w.Add<Dia::HTN::HTNPlannerComponent>(e);
    cmp->SetDomain(&domain);
    cmp->SetRegistry(&ops);
    cmp->SetRootTask(Dia::Core::StringCRC("Root"));
    cmp->Replan(w.conditions);

    auto mod = std::make_unique<AIInspectorModuleTestable>();
    Json::Value entities; unsigned hash = 0;
    for (int i = 0; i < 3; ++i)
    {
        mod->SetFrame(10 + i);
        mod->BuildHTNPayload(w.domain, entities, hash);
        cmp->Tick(nullptr);
    }
    const Json::Value& hist = entities[0]["plan_history"];
    ASSERT_EQ(hist.size(), 1u);
    EXPECT_EQ(hist[0]["reason"].asString(), "initial");
    EXPECT_EQ(hist[0]["task_count"].asInt(), 3);
    EXPECT_EQ(hist[0]["tasks"][2].asString(), "ReportStatus");

    // Replan with the same domain gives the same sequence: no new entry.
    cmp->Replan(w.conditions);
    mod->BuildHTNPayload(w.domain, entities, hash);
    EXPECT_EQ(entities[0]["plan_history"].size(), 1u);
}

TEST(DiaAIInspectorModule_HTN, NoPlan_HasPlanFalse)
{
    AIInspectorModuleTestable::ResetHTNHistory();
    AIWorld w;
    auto e = w.domain.CreateEntity("Idle");
    ASSERT_NE(w.Add<Dia::HTN::HTNPlannerComponent>(e), nullptr);
    auto mod = std::make_unique<AIInspectorModuleTestable>();
    Json::Value entities; unsigned hash = 0;
    mod->BuildHTNPayload(w.domain, entities, hash);
    ASSERT_EQ(entities.size(), 1u);
    EXPECT_FALSE(entities[0]["has_plan"].asBool());
}

#endif // DIA_DEBUG
