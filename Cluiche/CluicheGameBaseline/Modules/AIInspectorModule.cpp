#include "Modules/AIInspectorModule.h"

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaEntity/Domain.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include "Modules/AIBudgetModule.h"
#include <DiaAIBudget/AIBudgetScheduler.h>
#include <DiaUtilityAI/UtilitySetComponent.h>
#include <DiaUtilityAI/UtilitySet.h>
#include <DiaRules/RuleSetComponent.h>
#include <DiaRules/RuleSet.h>
#include <DiaHTN/HTNPlannerComponent.h>
#include <DiaHTN/HTNPlan.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaEntity/Entity.h>

#include <cstdio>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "Modules/EntityModule.h"

// ---------------------------------------------------------------------------
// Server-side HTN plan history (PD-004: STL allowed in .cpp)
// ---------------------------------------------------------------------------
namespace {

struct PlanHistoryEntry
{
    int                   planIndex  = 0;
    int                   startFrame = 0;
    int                   endFrame   = -1;  // -1 means current / still active
    std::string           reason;           // "initial" or "replan"
    std::vector<uint32_t> taskOperatorCRCs; // whole plan, in order
};

struct EntityHTNState
{
    std::deque<PlanHistoryEntry> history;   // ring-capped at kMaxDepth
    unsigned int                 lastPlanHash  = 0;
    int                          nextPlanIndex = 0;
    static constexpr int         kMaxDepth     = 8;
};

std::unordered_map<uint32_t, EntityHTNState> sHTNHistory;
std::unordered_map<uint32_t, std::string>    sDebugNames;

} // anonymous namespace

namespace Cluiche { namespace AppFlow {

const Dia::Core::StringCRC AIInspectorModule::kTypeId("AIInspectorModule");
const Dia::Core::StringCRC AIInspectorModule::kBudgetTopic("ai_budget.state");
const Dia::Core::StringCRC AIInspectorModule::kUtilityTopic("utility_ai.state");
const Dia::Core::StringCRC AIInspectorModule::kRulesTopic("rules.state");
const Dia::Core::StringCRC AIInspectorModule::kHTNTopic("htn.state");

void AIInspectorModule::RegisterDebugName(const Dia::Core::StringCRC& crc, const char* name)
{
    if (name)
        sDebugNames[crc.Value()] = name;
}

std::string AIInspectorModule::ResolveName(const Dia::Core::StringCRC& crc)
{
    return ResolveName(static_cast<uint32_t>(crc.Value()));
}

std::string AIInspectorModule::ResolveName(uint32_t crcValue)
{
    auto it = sDebugNames.find(crcValue);
    if (it != sDebugNames.end())
        return it->second;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", crcValue);
    return buf;
}

void AIInspectorModule::ClearDebugNames()
{
    sDebugNames.clear();
}

void AIInspectorModule::ResetHTNHistory()
{
    sHTNHistory.clear();
}

AIInspectorModule::AIInspectorModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{}

AIInspectorModule::~AIInspectorModule() = default;

void AIInspectorModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    mPublishWriter.Connect(app);
}

Dia::ApplicationFlow::StartResult AIInspectorModule::DoStart()
{
    DIA_LOG_INFO("Application", "AIInspectorModule::DoStart");
    ResetHTNHistory();

    // Resolve AIBudgetModule from the same PU (graceful — may not be present on all stages).
    // AIBudgetModule uses kInstanceId rather than kTypeId, so we use FindModule directly.
    {
        Dia::ApplicationFlow::ProcessingUnit* pu = GetProcessingUnit();
        if (pu)
        {
            auto* found = pu->FindModule(Dia::AIBudget::AIBudgetModule::kInstanceId);
            if (found)
                mBudgetModule = static_cast<Dia::AIBudget::AIBudgetModule*>(found);
            else
                DIA_LOG_WARNING("Application", "AIInspectorModule: AIBudgetModule not found — budget source disabled");
        }
    }

    return Dia::ApplicationFlow::StartResult::kReady;
}

void AIInspectorModule::DoUpdate(const Dia::SimTime::SimTimeContext& ctx)
{
    const float dt = ctx.gameDt.AsFloatInSeconds();
    DIA_TRACE_ZONE("AIInspectorModule::DoUpdate", Dia::Observation::Trace::Category::kNone);

    ++mFrameCounter;

    PushBudget(dt);
    PushUtilityAI();
    PushRules();
    PushHTN();
}

Dia::ApplicationFlow::StopResult AIInspectorModule::DoStop()
{
    DIA_LOG_INFO("Application", "AIInspectorModule::DoStop");
    mBudgetModule = nullptr;
    ResetHTNHistory();
    return Dia::ApplicationFlow::StopResult::kDone;
}

// ---------------------------------------------------------------------------
// PushBudget — 1 Hz periodic push with rolling 60-frame history
// ---------------------------------------------------------------------------
void AIInspectorModule::PushBudget(float deltaTime)
{
    auto* budgetMod = mBudgetModule;
    if (!budgetMod)
        return;

    // Record this frame into the ring buffer
    const Dia::AIBudget::AIBudgetResult& result = budgetMod->GetLastResult();
    const float budgetMs = budgetMod->GetBudgetMs();

    DIA_ASSERT(mBudgetHistoryHead >= 0 && mBudgetHistoryHead < kBudgetHistoryDepth,
        "AIInspectorModule::PushBudget — mBudgetHistoryHead out of range (%d)", mBudgetHistoryHead);
    DIA_ASSERT(mBudgetHistoryCount >= 0 && mBudgetHistoryCount <= kBudgetHistoryDepth,
        "AIInspectorModule::PushBudget — mBudgetHistoryCount out of range (%d)", mBudgetHistoryCount);

    BudgetFrame& slot = mBudgetHistory[mBudgetHistoryHead];
    slot.frameIndex      = mBudgetFrameIdx++;
    slot.usedMs          = result.usedMs;
    slot.systemsRun      = result.systemsRun;
    slot.systemsDeferred = result.systemsDeferred;
    slot.budgetMs        = budgetMs;

    mBudgetHistoryHead = (mBudgetHistoryHead + 1) % kBudgetHistoryDepth;
    if (mBudgetHistoryCount < kBudgetHistoryDepth)
        ++mBudgetHistoryCount;

    // Periodic push at kBudgetPeriodSec
    mBudgetAccSec += deltaTime;
    if (mBudgetAccSec < kBudgetPeriodSec)
        return;

    mBudgetAccSec -= kBudgetPeriodSec;

    InspectorPublishEvent evt;
    evt.topic   = kBudgetTopic;
    evt.payload = BuildBudgetPayload();

    mPublishSink.Publish(evt.topic, evt.payload, evt.mode);
}

// Spec shape (diaaiinspector ai_budget.state): ms converted to integer microseconds.
Json::Value AIInspectorModule::BuildBudgetPayload() const
{
    auto toUs = [](float ms) { return static_cast<int>(ms * 1000.0f + 0.5f); };

    Json::Value history(Json::arrayValue);
    const int count = mBudgetHistoryCount;
    const int head  = mBudgetHistoryHead;
    for (int i = 0; i < count; ++i)
    {
        const int idx = (head - count + i + kBudgetHistoryDepth) % kBudgetHistoryDepth;
        const BudgetFrame& f = mBudgetHistory[idx];
        Json::Value entry;
        entry["frame"]            = f.frameIndex;
        entry["used_us"]          = toUs(f.usedMs);
        entry["systems_run"]      = f.systemsRun;
        entry["systems_deferred"] = f.systemsDeferred;
        history.append(entry);
    }

    Json::Value payload;
    if (count > 0)
    {
        const int lastIdx = (head - 1 + kBudgetHistoryDepth) % kBudgetHistoryDepth;
        const BudgetFrame& last = mBudgetHistory[lastIdx];
        payload["frame"]            = last.frameIndex;
        payload["budget_us"]        = toUs(last.budgetMs);
        payload["used_us"]          = toUs(last.usedMs);
        payload["systems_run"]      = last.systemsRun;
        payload["systems_deferred"] = last.systemsDeferred;
    }
    else
    {
        payload["frame"]            = 0;
        payload["budget_us"]        = 0;
        payload["used_us"]          = 0;
        payload["systems_run"]      = 0;
        payload["systems_deferred"] = 0;
    }
    payload["history"] = history;
    return payload;
}

// ---------------------------------------------------------------------------
// Utility
// ---------------------------------------------------------------------------
void AIInspectorModule::BuildUtilityPayload(Dia::Entity::Domain& domain, Json::Value& outEntities, unsigned int& outHash)
{
    outEntities = Json::Value(Json::arrayValue);
    outHash = 0;

    for (uint32_t i = 0; i < Dia::Entity::kMaxEntitiesPerDomain; ++i)
    {
        Dia::Entity::Entity entity = domain.GetAliveEntity(i);
        if (!entity.IsValid())
            continue;

        const Dia::UtilityAI::UtilitySetComponent* comp =
            domain.GetComponent<Dia::UtilityAI::UtilitySetComponent>(entity);
        if (!comp)
            continue;

        Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 32> ids;
        Dia::Core::Containers::DynamicArrayC<float, 32> scores;
        const Dia::UtilityAI::UtilitySet* utilitySet = comp->GetUtilitySet();
        if (utilitySet)
            utilitySet->GetLastFrameScores(ids, scores);

        const uint32_t count = ids.Size() < scores.Size() ? ids.Size() : scores.Size();

        // Winner = highest score; no winner when everything scored zero.
        int   winner      = -1;
        float winnerScore = 0.0f;
        for (uint32_t s = 0; s < count; ++s)
        {
            if (scores[s] > winnerScore)
            {
                winnerScore = scores[s];
                winner      = static_cast<int>(s);
            }
        }

        Json::Value entry;
        entry["id"] = static_cast<Json::UInt>(entity.GetIndex());
        const char* dbgName = domain.GetDebugName(entity);
        entry["name"] = dbgName ? dbgName : "";
        if (winner >= 0)
            entry["winner"] = ResolveName(ids[winner]);

        Json::Value actionsArr(Json::arrayValue);
        unsigned int h = entity.GetIndex() * 2654435761u;
        for (uint32_t s = 0; s < count; ++s)
        {
            Json::Value action;
            action["id"]    = ResolveName(ids[s]);
            action["score"] = scores[s];
            actionsArr.append(action);
            // Quantise so jitter below 0.05 does not republish every frame.
            h = (h ^ ids[s].Value()) * 16777619u;
            h = (h ^ static_cast<unsigned int>(scores[s] * 20.0f)) * 16777619u;
        }
        entry["actions"] = actionsArr;

        outHash ^= h;
        outEntities.append(entry);
    }
    outHash ^= static_cast<unsigned int>(outEntities.size()) * 987654321u;
}

void AIInspectorModule::PushUtilityAI()
{
    auto* entityMod = mEntityRef.Get();
    if (!entityMod)
        return;

    Json::Value entities;
    unsigned int hash = 0;
    BuildUtilityPayload(entityMod->GetDomain(), entities, hash);

    if (hash == mUtilityAILastHash)
        return;
    mUtilityAILastHash = hash;

    InspectorPublishEvent evt;
    evt.topic               = kUtilityTopic;
    evt.payload["entities"] = entities;
    evt.payload["frame"]    = static_cast<Json::UInt64>(mFrameCounter);

    mPublishSink.Publish(evt.topic, evt.payload, evt.mode);
}

// ---------------------------------------------------------------------------
// Rules
// ---------------------------------------------------------------------------
void AIInspectorModule::BuildRulesPayload(Dia::Entity::Domain& domain, Json::Value& outEntities, unsigned int& outHash)
{
    outEntities = Json::Value(Json::arrayValue);
    outHash = 0;

    for (uint32_t i = 0; i < Dia::Entity::kMaxEntitiesPerDomain; ++i)
    {
        Dia::Entity::Entity entity = domain.GetAliveEntity(i);
        if (!entity.IsValid())
            continue;

        const Dia::Rules::RuleSetComponent* comp =
            domain.GetComponent<Dia::Rules::RuleSetComponent>(entity);
        if (!comp)
            continue;

        const Dia::Rules::RuleSet* ruleSet = comp->GetRuleSet();
        if (!ruleSet)
            continue;

        Dia::Core::Containers::DynamicArrayC<Dia::Rules::RuleSet::RuleFireEntry, 16> fired;
        const int firedCount = ruleSet->GetLastFireReport(fired);

        auto wasFired = [&fired](const Dia::Core::StringCRC& id) {
            for (uint32_t f = 0; f < fired.Size(); ++f)
                if (fired[f].ruleId == id)
                    return true;
            return false;
        };

        Json::Value entry;
        entry["id"] = static_cast<Json::UInt>(entity.GetIndex());
        const char* dbgName = domain.GetDebugName(entity);
        entry["name"]        = dbgName ? dbgName : "";
        entry["rules_fired"] = firedCount;

        unsigned int h = entity.GetIndex() * 2654435761u;
        Json::Value rulesArr(Json::arrayValue);
        const int ruleCount = ruleSet->GetRuleCount();
        for (int r = 0; r < ruleCount; ++r)
        {
            const Dia::Rules::RuleDef* def = ruleSet->GetRuleAt(r);
            if (!def)
                continue;

            const bool didFire = wasFired(def->id);
            Json::Value rule;
            rule["id"]    = ResolveName(def->id);
            rule["fired"] = didFire;

            // Actions a rule dispatches when it fires; empty when it did not (spec: current frame).
            Json::Value actionsArr(Json::arrayValue);
            if (didFire)
                for (uint32_t a = 0; a < def->actions.Size(); ++a)
                    actionsArr.append(ResolveName(def->actions[a]));
            rule["actions"] = actionsArr;

            rulesArr.append(rule);
            h = (h ^ def->id.Value()) * 16777619u;
            h = (h ^ (didFire ? 1u : 0u)) * 16777619u;
        }
        entry["rules"] = rulesArr;

        outHash ^= h;
        outEntities.append(entry);
    }
    outHash ^= static_cast<unsigned int>(outEntities.size()) * 987654321u;
}

void AIInspectorModule::PushRules()
{
    auto* entityMod = mEntityRef.Get();
    if (!entityMod)
        return;

    Json::Value entities;
    unsigned int hash = 0;
    BuildRulesPayload(entityMod->GetDomain(), entities, hash);

    if (hash == mRulesLastHash)
        return;
    mRulesLastHash = hash;

    InspectorPublishEvent evt;
    evt.topic                 = kRulesTopic;
    evt.payload["frame"]      = static_cast<Json::UInt64>(mFrameCounter);
    evt.payload["debug_only"] = true;
    evt.payload["entities"]   = entities;

    mPublishSink.Publish(evt.topic, evt.payload, evt.mode);
}

// ---------------------------------------------------------------------------
// HTN
//
// Not published: `diverged` (HTNPlannerComponent::HasDiverged needs a live IConditionContext the inspector does
// not have). plan_history `reason` is "initial" or "replan" only.
// ---------------------------------------------------------------------------
void AIInspectorModule::BuildHTNPayload(Dia::Entity::Domain& domain, Json::Value& outEntities, unsigned int& outHash)
{
    outEntities = Json::Value(Json::arrayValue);
    outHash = 0;

    for (uint32_t i = 0; i < Dia::Entity::kMaxEntitiesPerDomain; ++i)
    {
        Dia::Entity::Entity entity = domain.GetAliveEntity(i);
        if (!entity.IsValid())
            continue;

        const Dia::HTN::HTNPlannerComponent* comp =
            domain.GetComponent<Dia::HTN::HTNPlannerComponent>(entity);
        if (!comp)
            continue;

        const uint32_t entityIdx = entity.GetIndex();
        EntityHTNState& state    = sHTNHistory[entityIdx];
        const int frame          = static_cast<int>(mFrameCounter);

        Json::Value entry;
        entry["id"] = static_cast<Json::UInt>(entityIdx);
        const char* dbgName = domain.GetDebugName(entity);
        entry["name"] = dbgName ? dbgName : "";

        unsigned int h = entityIdx * 2654435761u;

        const bool hasPlan = comp->HasActivePlan();
        entry["has_plan"] = hasPlan;

        if (hasPlan)
        {
            const Dia::HTN::HTNPlan* plan = comp->GetActivePlan();
            const int  taskCount  = plan->GetTaskCount();
            const bool isComplete = plan->IsComplete();
            const int  cursor     = plan->GetCurrentTaskIndex();

            // Identity of the plan = its whole operator sequence (not the cursor), so advancing is not a new plan.
            unsigned int planHash = static_cast<unsigned int>(taskCount) * 2654435761u;
            std::vector<uint32_t> sequence;
            sequence.reserve(static_cast<size_t>(taskCount));
            for (int t = 0; t < taskCount; ++t)
            {
                const uint32_t op = plan->GetTask(t).operatorId.Value();
                sequence.push_back(op);
                planHash = (planHash ^ op) * 16777619u;
            }

            if (planHash != state.lastPlanHash || state.history.empty())
            {
                if (!state.history.empty() && state.history.back().endFrame == -1)
                    state.history.back().endFrame = frame;

                PlanHistoryEntry he;
                he.planIndex        = state.nextPlanIndex++;
                he.startFrame       = frame;
                he.reason           = state.history.empty() ? "initial" : "replan";
                he.taskOperatorCRCs = sequence;
                state.history.push_back(std::move(he));
                if (static_cast<int>(state.history.size()) > EntityHTNState::kMaxDepth)
                    state.history.pop_front();

                state.lastPlanHash = planHash;
            }
            else if (state.history.back().endFrame != -1)
            {
                state.history.back().endFrame = -1; // same plan became active again
            }

            entry["task_count"]  = taskCount;
            entry["is_complete"] = isComplete;
            if (!isComplete)
            {
                entry["current_task"]       = ResolveName(plan->CurrentTask().operatorId);
                entry["current_task_index"] = cursor;
            }

            Json::Value tasksArr(Json::arrayValue);
            for (int t = 0; t < taskCount; ++t)
            {
                const Dia::HTN::HTNTask& task = plan->GetTask(t);
                Json::Value tj;
                tj["index"]    = t;
                tj["operator"] = ResolveName(task.operatorId);
                Json::Value params(Json::arrayValue);
                for (uint32_t p = 0; p < task.params.Size(); ++p)
                    params.append(ResolveName(task.params[p]));
                tj["params"] = params;
                tj["done"]   = isComplete || t < cursor;
                tasksArr.append(tj);
            }
            entry["tasks"] = tasksArr;

            h = (h ^ planHash) * 16777619u;
            h = (h ^ static_cast<unsigned int>(isComplete ? taskCount : cursor)) * 16777619u;
        }
        else
        {
            if (!state.history.empty() && state.history.back().endFrame == -1)
                state.history.back().endFrame = frame;
            state.lastPlanHash = 0;
        }

        Json::Value historyArr(Json::arrayValue);
        for (const PlanHistoryEntry& he : state.history)
        {
            Json::Value hj;
            hj["plan_index"]  = he.planIndex;
            hj["start_frame"] = he.startFrame;
            hj["end_frame"]   = he.endFrame;
            hj["reason"]      = he.reason;
            hj["task_count"]  = static_cast<int>(he.taskOperatorCRCs.size());
            Json::Value tasks(Json::arrayValue);
            for (uint32_t crc : he.taskOperatorCRCs)
                tasks.append(ResolveName(crc));
            hj["tasks"] = tasks;
            historyArr.append(hj);
            h = (h ^ static_cast<unsigned int>(he.planIndex)) * 16777619u;
        }
        entry["plan_history"] = historyArr;

        outHash ^= h;
        outEntities.append(entry);
    }
    outHash ^= static_cast<unsigned int>(outEntities.size()) * 987654321u;
}

void AIInspectorModule::PushHTN()
{
    auto* entityMod = mEntityRef.Get();
    if (!entityMod)
        return;

    Json::Value entities;
    unsigned int hash = 0;
    BuildHTNPayload(entityMod->GetDomain(), entities, hash);

    if (hash == mHTNLastHash)
        return;
    mHTNLastHash = hash;

    InspectorPublishEvent evt;
    evt.topic               = kHTNTopic;
    evt.payload["frame"]    = static_cast<Json::UInt64>(mFrameCounter);
    evt.payload["entities"] = entities;

    mPublishSink.Publish(evt.topic, evt.payload, evt.mode);
}

} } // namespace Cluiche::AppFlow

namespace { using AIInspectorModule_ = Cluiche::AppFlow::AIInspectorModule; }
DIA_MODULE(AIInspectorModule_);
DIA_DESCRIBE(AIInspectorModule_::kTypeId,
    "Pushes AI inspector payloads (budget/utility/rules/HTN) to the debug server");

#endif // DIA_DEBUG
