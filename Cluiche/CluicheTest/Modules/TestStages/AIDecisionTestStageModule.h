#pragma once
#include "Modules/TestStages/TestStageModuleBase.h"
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaBlackboard/BlackboardComponent.h>
#include <DiaCondition/ConditionRegistry.h>
#include <DiaRules/RuleActionRegistry.h>
#include <DiaRules/RuleSetComponent.h>
#include <DiaUtilityAI/UtilitySet.h>
#include <DiaUtilityAI/UtilitySetComponent.h>
#include <DiaSimTime/SimTimeBudget.h>
#include <DiaAIBudget/IAIBudgetedSystem.h>
#include <DiaHTN/HTNDomain.h>
#include <DiaHTN/OperatorRegistry.h>
#include <DiaEntity/Entity.h>
#include "Modules/EntityModule.h"
#include "Modules/AIBudgetModule.h"
#include <memory>
#include <vector>

#ifdef DIA_DEBUG
#include "Modules/VisualDebuggerModule.h"
#include "Modules/TestStages/Drawers/AIDecisionTestDrawer.h"
#endif

namespace CluicheTest {

class AIDecisionTestStageModule : public TestStageModuleBase
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "Integration stage: Condition + Rules + UtilityAI (sync/async) + DiaSimTime";
    static constexpr unsigned int kMinDisplayFrames = 150; // 5 s at 30 Hz

    explicit AIDecisionTestStageModule(const Dia::Core::StringCRC& instanceId);
    ~AIDecisionTestStageModule() override;

protected:
    Dia::Core::StringCRC GetStageName() const override;
    unsigned int GetBudgetFrames() const override { return 120; }
    const Dia::Core::StringCRC* GetCheckpointNames(unsigned int& outCount) const override;
    void OnStart(Dia::Automation::AutomationService* service) override;
    void OnUpdate(float deltaTime) override;
    void OnStop() override;

private:
    void SetupAI();
    void SetupActors();
    void DriveActors(float dt);
    static Dia::HTN::TaskResult StepOperator(void* operatorContext,
        const Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 8>& params);
    void RegisterCheckpoints(Dia::Automation::AutomationService* service);
    bool AllCheckpointsPassed() const;

    static void OnUtilityAsyncResult(Dia::UtilityAI::UtilitySelection result, void* userData);

    // --- Data ---
    Dia::Blackboard::BlackboardComponent    mBlackboard;
    std::unique_ptr<Dia::Condition::ConditionRegistry> mConditionRegistry;

    Dia::Rules::RuleActionRegistry          mActionRegistry;
    Dia::Rules::RuleSetComponent            mRuleSetComponent;
    Dia::UtilityAI::UtilitySetComponent     mUtilitySetComponent;
    Dia::SimTime::SimTimeBudget              mBudget;

    // Checkpoint flags
    bool mConditionHealthLow       = false;
    bool mConditionEnemyVisible    = false;
    bool mRulesCallForHelpFired    = false;
    bool mUtilityFleeWins          = false;
    bool mBudgetAsyncCompleted     = false;

    // Separate UtilitySet instance owned for the async evaluation path
    Dia::UtilityAI::UtilitySet              mAsyncUtilitySet;

    // Live blackboard mirrors for the drawer (updated each frame from the blackboard)
    float mLiveHealth        = 0.0f;
    bool  mLiveEnemyVisible  = false;
    float mLiveEnemyDistance = 0.0f;

    // --- Live actors: entities in the EntityModule domain that DiaAIInspector can see ---
    // Each actor owns a blackboard + condition registry, and carries Utility / Rules / HTN components.
    // Their inputs sweep over time so winners, rule fires and plans keep changing.
    struct Actor
    {
        Dia::Entity::Entity                                entity;
        Dia::Blackboard::BlackboardComponent               bb;
        std::unique_ptr<Dia::Condition::ConditionRegistry> conditions;
        float                                              phase         = 0.0f;
        int                                                taskTicks     = 0;
        bool                                               configured    = false;
        bool                                               lastVisible   = false;
    };

    // Runs DriveActors under the AIBudgetModule's per-frame budget (gives the inspector real budget numbers).
    class ActorDriver final : public Dia::AIBudget::IAIBudgetedSystem
    {
    public:
        explicit ActorDriver(AIDecisionTestStageModule& owner) : mOwner(owner) {}
        Dia::Core::StringCRC GetSystemId() const override { return Dia::Core::StringCRC("AIDecisionActorDriver"); }
        void UpdateBudgeted(float) override { mOwner.DriveActors(mOwner.mLastDt); }
    private:
        AIDecisionTestStageModule& mOwner;
    };

    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::EntityModule> mEntityRef{this};
    Dia::ApplicationFlow::ModuleRef<Dia::AIBudget::AIBudgetModule>  mBudgetRef{this, Dia::AIBudget::AIBudgetModule::kInstanceId};

    std::vector<std::unique_ptr<Actor>> mActors;
    Dia::Rules::RuleActionRegistry      mActorActions;   // no-op handlers: actors must not trip the stage checkpoints
    Dia::HTN::HTNDomain                 mHtnDomain;
    Dia::HTN::OperatorRegistry          mHtnOperators;
    ActorDriver                         mActorDriver{*this};
    bool                                mActorDriverRegistered = false;
    // Scheduler the driver was registered with. ModuleRef::Get() returns null once AIBudgetModule is stopping (it
    // stops before this stage's DoStop), so OnStop unregisters through this pointer; the scheduler is a member of
    // the module object, which outlives the stage run.
    Dia::AIBudget::AIBudgetScheduler*   mActorScheduler = nullptr;
    float                               mSimTime = 0.0f;
    float                               mLastDt  = 1.0f / 30.0f;

    // State
    bool mAIReady                  = false;
    bool mAsyncSubmitted           = false;
    bool mAllPassed                = false;

#ifdef DIA_DEBUG
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::VisualDebuggerModule> mVisualDebuggerRef{this};
    std::unique_ptr<AIDecisionTestDrawer> mDrawer;
#endif
};

} // namespace CluicheTest
