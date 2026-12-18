#include "Modules/TestStages/AIDecisionTestStageModule.h"

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaAutomation/AutomationService.h>
#include <DiaBlackboard/Blackboard.h>
#include <DiaCondition/ConditionExpr.h>
#include <DiaRules/RuleSet.h>
#include <DiaUtilityAI/UtilitySet.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaEntity/ComponentPool.h>
#include <DiaHTN/HTNPlannerComponent.h>
#include <DiaHTN/HTNPlan.h>
#ifdef DIA_DEBUG
#include "Modules/AIInspectorModule.h"
#endif
#include <cmath>

namespace CluicheTest {

const Dia::Core::StringCRC AIDecisionTestStageModule::kTypeId("AIDecisionTestStageModule");

// JSON for the rule set: health < 50 fires CallForHelp
static constexpr const char* kRuleSetJson = R"({
    "rules": [
        {
            "id": "health_low_call_for_help",
            "guard": { "slot": "self", "field": "health", "op": "<", "value": 50.0 },
            "actions": ["CallForHelp"]
        }
    ]
})";

// JSON for the utility set:
//   Attack: prereq enemy.visible == true, linear scorer on enemy.distance (high when near, so invert)
//   Flee:   no prereq, logistic scorer on self.health inverted (high score when health low)
static constexpr const char* kUtilitySetJson = R"({
    "actions": [
        {
            "id": "Attack",
            "prerequisite": { "slot": "enemy", "field": "visible", "op": "==", "value": true },
            "scorers": [
                {
                    "slot": "enemy",
                    "field": "distance",
                    "input_min": 0.0,
                    "input_max": 20.0,
                    "curve": { "shape": "linear", "invert": true }
                }
            ]
        },
        {
            "id": "Flee",
            "scorers": [
                {
                    "slot": "self",
                    "field": "health",
                    "input_min": 0.0,
                    "input_max": 100.0,
                    "curve": { "shape": "logistic", "param": 10.0, "invert": true }
                }
            ]
        }
    ]
})";

// --- Live actors (entities the AI inspector can see) ---------------------------------------------------------
// Utility: Attack needs the enemy in view, Patrol needs it out of view, Flee always scores (low health = high).
static constexpr const char* kActorUtilityJson = R"({
    "actions": [
        {
            "id": "Attack",
            "prerequisite": { "slot": "enemy", "field": "visible", "op": "==", "value": true },
            "scorers": [ { "slot": "enemy", "field": "distance", "input_min": 0.0, "input_max": 20.0,
                           "curve": { "shape": "linear", "invert": true } } ]
        },
        {
            "id": "Patrol",
            "prerequisite": { "slot": "enemy", "field": "visible", "op": "==", "value": false },
            "scorers": [ { "slot": "self", "field": "health", "input_min": 0.0, "input_max": 100.0,
                           "curve": { "shape": "linear" } } ]
        },
        {
            "id": "Flee",
            "scorers": [ { "slot": "self", "field": "health", "input_min": 0.0, "input_max": 100.0,
                           "curve": { "shape": "logistic", "param": 10.0, "invert": true } } ]
        }
    ]
})";

static constexpr const char* kActorRulesJson = R"({
    "rules": [
        { "id": "health_low_call_for_help", "guard": { "slot": "self", "field": "health", "op": "<",  "value": 50.0 }, "actions": ["CallForHelp"] },
        { "id": "health_high_rest",         "guard": { "slot": "self", "field": "health", "op": ">=", "value": 80.0 }, "actions": ["Rest"] }
    ]
})";

// HTN: engage while the enemy is in view, otherwise advance and hold. Re-planned whenever visibility flips.
static constexpr const char* kActorHtnJson = R"({
    "tasks": {
        "Root": { "type": "compound", "methods": [
            { "id": "engage", "precondition": { "slot": "enemy", "field": "visible", "op": "==", "value": true },
              "subtasks": ["Advance", "Strike", "Report"] },
            { "id": "patrol", "subtasks": ["Advance", "Hold", "Report"] } ] },
        "Advance": { "type": "primitive", "operator": "MoveTo",       "params": ["staging_point"] },
        "Strike":  { "type": "primitive", "operator": "AttackTarget", "params": ["enemy_base"] },
        "Hold":    { "type": "primitive", "operator": "HoldPosition", "params": ["staging_point"] },
        "Report":  { "type": "primitive", "operator": "ReportStatus", "params": [] }
    }
})";

static constexpr int kActorOperatorTicks = 20; // each HTN operator "runs" for 20 Sim ticks (~0.7 s at 30 Hz)

AIDecisionTestStageModule::AIDecisionTestStageModule(const Dia::Core::StringCRC& instanceId)
    : TestStageModuleBase(instanceId)
{}

AIDecisionTestStageModule::~AIDecisionTestStageModule() = default;

Dia::Core::StringCRC AIDecisionTestStageModule::GetStageName() const
{
    return Dia::Core::StringCRC("AIDecisionTestStage");
}

const Dia::Core::StringCRC* AIDecisionTestStageModule::GetCheckpointNames(unsigned int& outCount) const
{
    static const Dia::Core::StringCRC names[] = {
        Dia::Core::StringCRC("ai.condition.health_low_passes"),
        Dia::Core::StringCRC("ai.condition.enemy_visible_passes"),
        Dia::Core::StringCRC("ai.rules.call_for_help_fired"),
        Dia::Core::StringCRC("ai.utility.flee_wins"),
        Dia::Core::StringCRC("ai.budget.utility_async_completed"),
    };
    outCount = 5;
    return names;
}

void AIDecisionTestStageModule::OnStart(Dia::Automation::AutomationService* service)
{
    SetupAI();
    SetupActors();
    RegisterCheckpoints(service);
}

/*static*/ Dia::HTN::TaskResult AIDecisionTestStageModule::StepOperator(
    void* operatorContext, const Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 8>&)
{
    auto* actor = static_cast<Actor*>(operatorContext);
    if (++actor->taskTicks >= kActorOperatorTicks)
    {
        actor->taskTicks = 0;
        return Dia::HTN::TaskResult::kSucceeded;
    }
    return Dia::HTN::TaskResult::kRunning;
}

void AIDecisionTestStageModule::SetupActors()
{
    auto* em = mEntityRef.Get();
    if (!em)
    {
        DIA_LOG_WARNING("Application", "AIDecisionTestStageModule: EntityModule not active; AI inspector actors disabled");
        return;
    }
    auto& domain = em->GetDomain();

    // Pools persist in the domain across stage runs. RegisterPool refuses a duplicate without taking ownership,
    // so free the rejected pool instead of leaking it.
    auto registerPool = [&domain](Dia::Entity::IComponentPool* pool)
    {
        if (!domain.RegisterPool(pool))
            delete pool;
    };
    registerPool(new Dia::Entity::ComponentPool<Dia::UtilityAI::UtilitySetComponent>(
        Dia::UtilityAI::UtilitySetComponent::kTypeId));
    registerPool(new Dia::Entity::ComponentPool<Dia::Rules::RuleSetComponent>(
        Dia::Rules::RuleSetComponent::kTypeId));
    registerPool(new Dia::Entity::ComponentPool<Dia::HTN::HTNPlannerComponent>(
        Dia::HTN::HTNPlannerComponent::kTypeId));

    // No-op handlers: the actors exist to be inspected, and must not set the stage's checkpoint flags.
    for (const char* name : { "CallForHelp", "Rest", "Attack", "Patrol", "Flee" })
        mActorActions.Register(Dia::Core::StringCRC(name), [](void*) {});

    for (const char* name : { "MoveTo", "AttackTarget", "HoldPosition", "ReportStatus" })
        mHtnOperators.Register(Dia::Core::StringCRC(name), &AIDecisionTestStageModule::StepOperator);

    {
        Json::Value root;
        Json::Reader().parse(kActorHtnJson, root);
        Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
        mHtnDomain = Dia::HTN::HTNDomain::LoadFromJson(root, errors);
        if (!mHtnDomain.IsValid())
            DIA_LOG_ERROR("Application", "AIDecisionTestStageModule: actor HTN domain failed to load");
    }

#ifdef DIA_DEBUG
    // Readable ids for the AI inspector payloads (everything is a CRC on the wire otherwise).
    for (const char* name : { "Attack", "Patrol", "Flee", "CallForHelp", "Rest",
                              "health_low_call_for_help", "health_high_rest",
                              "MoveTo", "AttackTarget", "HoldPosition", "ReportStatus",
                              "staging_point", "enemy_base" })
        Cluiche::AppFlow::AIInspectorModule::RegisterDebugName(Dia::Core::StringCRC(name), name);
#endif

    const char* names[] = { "Soldier_A", "Soldier_B" };
    const float phases[] = { 0.0f, 2.1f };
    const Json::Value cfg(Json::objectValue);
    for (int i = 0; i < 2; ++i)
    {
        auto actor = std::make_unique<Actor>();
        actor->phase  = phases[i];
        actor->entity = domain.CreateEntity(names[i]);
        domain.QueueAddComponent<Dia::UtilityAI::UtilitySetComponent>(actor->entity, cfg);
        domain.QueueAddComponent<Dia::Rules::RuleSetComponent>(actor->entity, cfg);
        domain.QueueAddComponent<Dia::HTN::HTNPlannerComponent>(actor->entity, cfg);

        auto& bb = actor->bb.GetBlackboard();
        bb.Register<float>(Dia::Core::StringCRC("health"))   = 100.0f;
        bb.Register<bool>(Dia::Core::StringCRC("visible"))   = false;
        bb.Register<float>(Dia::Core::StringCRC("distance")) = 10.0f;

        actor->conditions = std::make_unique<Dia::Condition::ConditionRegistry>(&bb);
        actor->conditions->RegisterFloat(Dia::Core::StringCRC("self"), Dia::Core::StringCRC("health"),
            [](void* d) { return static_cast<Dia::Blackboard::Blackboard*>(d)->Get<float>(Dia::Core::StringCRC("health")); });
        actor->conditions->RegisterBool(Dia::Core::StringCRC("enemy"), Dia::Core::StringCRC("visible"),
            [](void* d) { return static_cast<Dia::Blackboard::Blackboard*>(d)->Get<bool>(Dia::Core::StringCRC("visible")); });
        actor->conditions->RegisterFloat(Dia::Core::StringCRC("enemy"), Dia::Core::StringCRC("distance"),
            [](void* d) { return static_cast<Dia::Blackboard::Blackboard*>(d)->Get<float>(Dia::Core::StringCRC("distance")); });

        mActors.push_back(std::move(actor));
    }

    if (auto* budget = mBudgetRef.Get())
    {
        mActorScheduler        = &budget->GetScheduler();
        mActorDriverRegistered = mActorScheduler->Register(&mActorDriver);
    }
    else
    {
        DIA_LOG_WARNING("Application", "AIDecisionTestStageModule: AIBudgetModule not active; actors driven from OnUpdate");
    }
}

void AIDecisionTestStageModule::DriveActors(float dt)
{
    auto* em = mEntityRef.Get();
    if (!em)
        return;
    auto& domain = em->GetDomain();

    for (auto& up : mActors)
    {
        Actor& a = *up;
        auto* utility = domain.GetComponent<Dia::UtilityAI::UtilitySetComponent>(a.entity);
        auto* rules   = domain.GetComponent<Dia::Rules::RuleSetComponent>(a.entity);
        auto* htn     = domain.GetComponent<Dia::HTN::HTNPlannerComponent>(a.entity);
        if (!utility || !rules || !htn)
            continue; // components are applied at the entity module's EndOfFrame

        if (!a.configured)
        {
            Json::Value root;
            Json::Reader().parse(kActorUtilityJson, root);
            utility->SetUtilitySet(Dia::UtilityAI::UtilitySet::LoadFromJson(root));
            utility->SetRegistry(&mActorActions);

            root.clear();
            Json::Reader().parse(kActorRulesJson, root);
            rules->SetRuleSet(Dia::Rules::RuleSet::LoadFromJson(root));
            rules->SetRegistry(&mActorActions);

            htn->SetDomain(&mHtnDomain);
            htn->SetRegistry(&mHtnOperators);
            htn->SetRootTask(Dia::Core::StringCRC("Root"));
            a.configured = true;
        }

        // Inputs sweep so utility winners, rule fires and HTN plans keep changing.
        const float t        = mSimTime;
        const bool  visible  = std::fmod(t + a.phase * 2.0f, 6.0f) < 3.0f;
        auto& bb = a.bb.GetBlackboard();
        bb.Set<float>(Dia::Core::StringCRC("health"),   50.0f + 50.0f * std::sin(t * 0.5f + a.phase));
        bb.Set<bool> (Dia::Core::StringCRC("visible"),  visible);
        bb.Set<float>(Dia::Core::StringCRC("distance"), 10.0f + 10.0f * std::sin(t * 0.8f + a.phase));

        utility->Evaluate(*a.conditions, this, dt);
        rules->Evaluate(*a.conditions, this);

        const bool planDone = htn->HasActivePlan() && htn->GetActivePlan()->IsComplete();
        if (!htn->HasActivePlan() || planDone || visible != a.lastVisible)
        {
            a.taskTicks   = 0;
            a.lastVisible = visible;
            htn->Replan(*a.conditions);
        }
        else
        {
            htn->Tick(&a);
        }
    }
}

void AIDecisionTestStageModule::SetupAI()
{
    // --- Blackboard ---
    auto& bb = mBlackboard.GetBlackboard();
    // The module (and its blackboard) outlives a stage run; re-entering the stage must not re-register the slots.
    for (const char* slot : { "health", "visible", "distance" })
        if (bb.Has(Dia::Core::StringCRC(slot)))
            bb.Unregister(Dia::Core::StringCRC(slot));
    bb.Register<float>(Dia::Core::StringCRC("health")) = 30.0f;
    bb.Register<bool>(Dia::Core::StringCRC("visible"))  = true;
    bb.Register<float>(Dia::Core::StringCRC("distance")) = 5.0f;

    // --- ConditionRegistry bridging Blackboard slots ---
    // ConditionRegistry takes a void* data; callbacks receive it back.
    // We store the Blackboard pointer as data.
    mConditionRegistry = std::make_unique<Dia::Condition::ConditionRegistry>(&bb);

    mConditionRegistry->RegisterFloat(
        Dia::Core::StringCRC("self"), Dia::Core::StringCRC("health"),
        [](void* d) { return static_cast<Dia::Blackboard::Blackboard*>(d)->Get<float>(Dia::Core::StringCRC("health")); });

    mConditionRegistry->RegisterBool(
        Dia::Core::StringCRC("enemy"), Dia::Core::StringCRC("visible"),
        [](void* d) { return static_cast<Dia::Blackboard::Blackboard*>(d)->Get<bool>(Dia::Core::StringCRC("visible")); });

    mConditionRegistry->RegisterFloat(
        Dia::Core::StringCRC("enemy"), Dia::Core::StringCRC("distance"),
        [](void* d) { return static_cast<Dia::Blackboard::Blackboard*>(d)->Get<float>(Dia::Core::StringCRC("distance")); });

    // --- Action registry ---
    mActionRegistry.Register(Dia::Core::StringCRC("CallForHelp"),
        [](void* ctx) {
            auto* module = static_cast<AIDecisionTestStageModule*>(ctx);
            module->mRulesCallForHelpFired = true;
        });

    mActionRegistry.Register(Dia::Core::StringCRC("Attack"), [](void*) {});
    mActionRegistry.Register(Dia::Core::StringCRC("Flee"),
        [](void* ctx) {
            auto* module = static_cast<AIDecisionTestStageModule*>(ctx);
            module->mUtilityFleeWins = true;
        });

    // --- RuleSetComponent ---
    {
        Json::Value root;
        Json::Reader().parse(kRuleSetJson, root);
        mRuleSetComponent.SetRuleSet(Dia::Rules::RuleSet::LoadFromJson(root));
        mRuleSetComponent.SetRegistry(&mActionRegistry);
    }

    // --- UtilitySetComponent ---
    {
        Json::Value root;
        Json::Reader().parse(kUtilitySetJson, root);
        mUtilitySetComponent.SetUtilitySet(Dia::UtilityAI::UtilitySet::LoadFromJson(root));
        mUtilitySetComponent.SetRegistry(&mActionRegistry);
    }

    // Load a second UtilitySet for the async path (EvaluateAsync is non-const)
    {
        Json::Value root;
        Json::Reader().parse(kUtilitySetJson, root);
        mAsyncUtilitySet = Dia::UtilityAI::UtilitySet::LoadFromJson(root);
    }

    mAIReady = true;
}

void AIDecisionTestStageModule::RegisterCheckpoints(Dia::Automation::AutomationService* service)
{
    service->RegisterCheckpoint(this, Dia::Core::StringCRC("ai.condition.health_low_passes"),
        [this]() -> Dia::Automation::CheckpointResult {
            return { mConditionHealthLow,
                     mConditionHealthLow ? "ConditionExpr{health<50} passed" : "pending", 0.f };
        });

    service->RegisterCheckpoint(this, Dia::Core::StringCRC("ai.condition.enemy_visible_passes"),
        [this]() -> Dia::Automation::CheckpointResult {
            return { mConditionEnemyVisible,
                     mConditionEnemyVisible ? "ConditionExpr{enemy.visible==true} passed" : "pending", 0.f };
        });

    service->RegisterCheckpoint(this, Dia::Core::StringCRC("ai.rules.call_for_help_fired"),
        [this]() -> Dia::Automation::CheckpointResult {
            return { mRulesCallForHelpFired,
                     mRulesCallForHelpFired ? "RuleSet fired CallForHelp" : "pending", 0.f };
        });

    service->RegisterCheckpoint(this, Dia::Core::StringCRC("ai.utility.flee_wins"),
        [this]() -> Dia::Automation::CheckpointResult {
            return { mUtilityFleeWins,
                     mUtilityFleeWins ? "UtilitySet selected Flee" : "pending", 0.f };
        });

    service->RegisterCheckpoint(this, Dia::Core::StringCRC("ai.budget.utility_async_completed"),
        [this]() -> Dia::Automation::CheckpointResult {
            return { mBudgetAsyncCompleted,
                     mBudgetAsyncCompleted ? "EvaluateAsync callback fired" : "pending", 0.f };
        });
}

/*static*/ void AIDecisionTestStageModule::OnUtilityAsyncResult(
    Dia::UtilityAI::UtilitySelection /*result*/, void* userData)
{
    auto* self = static_cast<AIDecisionTestStageModule*>(userData);
    self->mBudgetAsyncCompleted = true;
}

bool AIDecisionTestStageModule::AllCheckpointsPassed() const
{
    return mConditionHealthLow && mConditionEnemyVisible
        && mRulesCallForHelpFired && mUtilityFleeWins && mBudgetAsyncCompleted;
}


void AIDecisionTestStageModule::OnUpdate(float deltaTime)
{
    if (!mAIReady) return;

    mLastDt   = deltaTime;
    mSimTime += deltaTime;
    if (!mActorDriverRegistered)
        DriveActors(deltaTime);

    auto& bb = mBlackboard.GetBlackboard();

    // Mirror live blackboard values for the drawer
    mLiveHealth        = bb.Get<float>(Dia::Core::StringCRC("health"));
    mLiveEnemyVisible  = bb.Get<bool>(Dia::Core::StringCRC("visible"));
    mLiveEnemyDistance = bb.Get<float>(Dia::Core::StringCRC("distance"));

#ifdef DIA_DEBUG
    if (!mDrawer)
    {
        auto* vd = mVisualDebuggerRef.Get();
        if (vd)
        {
            mDrawer = std::make_unique<AIDecisionTestDrawer>(
                mLiveHealth, mLiveEnemyVisible, mLiveEnemyDistance,
                mConditionHealthLow, mConditionEnemyVisible,
                mRulesCallForHelpFired, mUtilityFleeWins, mBudgetAsyncCompleted,
                mAllPassed,
                vd->GetLayerManager());
            vd->GetLayerManager().Register(mDrawer.get(), 20, Dia::Core::StringCRC("AIDecision"));
        }
    }
#endif

    // Frame 1: evaluate conditions, rules, utility (sync), then submit async
    if (GetFrameCount() == 1)
    {
        // Standalone condition expressions
        {
            Json::Value node;
            node["slot"] = "self"; node["field"] = "health"; node["op"] = "<"; node["value"] = 50.0;
            Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
            auto expr = Dia::Condition::ConditionExpr::LoadFromJson(node, errors);
            mConditionHealthLow = expr.Evaluate(*mConditionRegistry);
        }
        {
            Json::Value node;
            node["slot"] = "enemy"; node["field"] = "visible"; node["op"] = "=="; node["value"] = true;
            Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
            auto expr = Dia::Condition::ConditionExpr::LoadFromJson(node, errors);
            mConditionEnemyVisible = expr.Evaluate(*mConditionRegistry);
        }

        // Rules (sync) — fires CallForHelp action which sets mRulesCallForHelpFired
        mRuleSetComponent.Evaluate(*mConditionRegistry, this);

        // Utility (sync) — dispatch winner; Flee action handler sets mUtilityFleeWins
        mUtilitySetComponent.Evaluate(*mConditionRegistry, this, 0.0f);
    }

    // Frame 2: submit async evaluation (mAsyncUtilitySet loaded in SetupAI)
    if (GetFrameCount() == 2 && !mAsyncSubmitted)
    {
        mAsyncSubmitted = true;
        mAsyncUtilitySet.EvaluateAsync(
            *mConditionRegistry, mActionRegistry, this,
            mBudget, &AIDecisionTestStageModule::OnUtilityAsyncResult, this);
    }

    // Frame 3+: drain budget's one-shot queue until callback fires
    if (GetFrameCount() >= 3 && !mBudgetAsyncCompleted)
        mBudget.RunOneShots(10.0f);

    if (AllCheckpointsPassed())
    {
        mAllPassed = true;
        if (!IsResolved() && GetFrameCount() >= kMinDisplayFrames)
            ReportPassed();
    }
}

void AIDecisionTestStageModule::OnStop()
{
#ifdef DIA_DEBUG
    if (mDrawer)
    {
        if (auto* vd = mVisualDebuggerRef.Get())
            vd->GetLayerManager().Unregister(mDrawer->GetLayerName());
        mDrawer.reset();
    }
#endif

    if (mActorDriverRegistered && mActorScheduler)
        mActorScheduler->Unregister(&mActorDriver);
    mActorDriverRegistered = false;
    mActorScheduler        = nullptr;
    mActors.clear(); // the entities themselves are destroyed by EntityModule::DoStop
    mSimTime = 0.0f;

    mConditionRegistry.reset();
    mAIReady               = false;
    mAsyncSubmitted        = false;
    mAllPassed             = false;
    mLiveHealth            = 0.0f;
    mLiveEnemyVisible      = false;
    mLiveEnemyDistance     = 0.0f;
    mConditionHealthLow    = false;
    mConditionEnemyVisible = false;
    mRulesCallForHelpFired = false;
    mUtilityFleeWins       = false;
    mBudgetAsyncCompleted  = false;
}

} // namespace CluicheTest

namespace { using AIDecisionTestStageModule_ = CluicheTest::AIDecisionTestStageModule; }
DIA_MODULE(AIDecisionTestStageModule_);
DIA_DESCRIBE(AIDecisionTestStageModule_::kTypeId, "Integration stage: Condition + Rules + UtilityAI (sync/async) + DiaSimTime");
