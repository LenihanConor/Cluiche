#pragma once

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <DiaStreams/EventStreamWriter.h>
#include <DiaCore/CRC/StringCRC.h>
#include "Modules/EntityModule.h"
#include "Types/InspectorPublishEvent.h"
#include "Types/InspectorPublishStreamSink.h"
#include <DiaCore/Json/external/json/json.h>
#include <string>

namespace Dia { namespace AIBudget    { class AIBudgetModule; } }
namespace Dia { namespace Entity      { class Domain; } }

namespace Cluiche { namespace AppFlow {

class AIInspectorModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;

    // Topics the DiaAIInspector editor plugin subscribes to.
    static const Dia::Core::StringCRC kBudgetTopic;   // "ai_budget.state"
    static const Dia::Core::StringCRC kUtilityTopic;  // "utility_ai.state"
    static const Dia::Core::StringCRC kRulesTopic;    // "rules.state"
    static const Dia::Core::StringCRC kHTNTopic;      // "htn.state"
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "Pushes AI inspector payloads (budget/utility/rules/HTN) to the debug server";

    // Debug-name table: payload ids are CRCs, so games register the readable names of their actions, rules,
    // operators and operator params. Unregistered CRCs resolve to "0x%08X". Sim-PU only (no locking): register
    // from the same PU that runs this module.
    static void        RegisterDebugName(const Dia::Core::StringCRC& crc, const char* name);
    static std::string ResolveName(const Dia::Core::StringCRC& crc);
    static std::string ResolveName(uint32_t crcValue);
    static void        ClearDebugNames();

    explicit AIInspectorModule(const Dia::Core::StringCRC& instanceId);
    ~AIInspectorModule() override;

protected:
    void                              OnConnectStreams(Dia::ApplicationFlow::Application& app) override;
    Dia::ApplicationFlow::StartResult DoStart()          override;
    void                              DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult  DoStop()           override;

protected:
    // Payload builders (one pass over the domain). `outHash` changes whenever the published content changes.
    void BuildUtilityPayload(Dia::Entity::Domain& domain, Json::Value& outEntities, unsigned int& outHash);
    void BuildRulesPayload  (Dia::Entity::Domain& domain, Json::Value& outEntities, unsigned int& outHash);
    void BuildHTNPayload    (Dia::Entity::Domain& domain, Json::Value& outEntities, unsigned int& outHash);
    static void ResetHTNHistory();

    uint64_t mFrameCounter = 0;

    void PushBudget(float deltaTime);
    Json::Value BuildBudgetPayload() const;

    // AIBudgetModule resolved at DoStart() — uses kInstanceId, not kTypeId,
    // so cannot use ModuleRef<T> default. Resolved manually via PU module search.
    Dia::AIBudget::AIBudgetModule* mBudgetModule = nullptr;

    // Budget: 1 Hz periodic push with 60-frame rolling history
    static constexpr int   kBudgetHistoryDepth = 60;
    static constexpr float kBudgetPeriodSec    = 1.0f;

    struct BudgetFrame
    {
        int   frameIndex      = 0;
        float usedMs          = 0.0f;
        int   systemsRun      = 0;
        int   systemsDeferred = 0;
        float budgetMs        = 0.0f;
    };

    BudgetFrame mBudgetHistory[kBudgetHistoryDepth]{};
    int   mBudgetHistoryHead  = 0;
    int   mBudgetHistoryCount = 0;
    float mBudgetAccSec       = 0.0f;
    int   mBudgetFrameIdx     = 0;

private:
    void PushUtilityAI();
    void PushRules();
    void PushHTN();

    Dia::ApplicationFlow::ModuleRef<EntityModule> mEntityRef{this};

    Dia::ApplicationFlow::EventStreamWriter<InspectorPublishEvent> mPublishWriter{
        this, Dia::Core::StringCRC("InspectorPublish")};
    // Sim-side sink: kLatest/kOrdered publishes travel to Main over the InspectorPublish stream.
    InspectorPublishStreamSink mPublishSink{
        [this](const InspectorPublishEvent& e) { return mPublishWriter.Send(e); }};

    // UtilityAI/Rules/HTN: last hash for change detection
    unsigned int mUtilityAILastHash = 0;
    unsigned int mRulesLastHash     = 0;
    unsigned int mHTNLastHash       = 0;
};

} } // namespace Cluiche::AppFlow

#endif // DIA_DEBUG
