#include <DiaApplicationFlowEditor/V2/RiskAssessor.h>
#include <DiaApplicationFlowEditor/V2/Commands/PUCommands.h>
#include <DiaApplicationFlowEditor/V2/Commands/ModuleCommands.h>
#include <DiaApplicationFlowEditor/V2/Commands/StreamCommands.h>
#include <DiaApplicationFlowEditor/V2/Commands/StageCommands.h>
#include <cstdio>
#include <cstring>

namespace Dia { namespace ApplicationFlow { namespace Editor {

    namespace
    {
        // The single table of risky conditions (live-connected only).
        struct RiskEntry
        {
            const char*   commandType;
            RiskCondition condition;
            const char*   description;
        };

        const RiskEntry kRiskTable[] = {
            { "RemovePU",            RiskCondition::RemovePU,
              "Removing a processing unit while the game is running will crash the live instance." },
            { "RemoveModule",        RiskCondition::RemoveModule,
              "Removing a module while the game is running may cause undefined behaviour in the live instance." },
            { "SetStreamCapacity",   RiskCondition::ChangeStreamCapacity,
              "Changing stream capacity while the game is running may corrupt in-flight messages." },
            { "SetStreamMaxReaders", RiskCondition::ChangeStreamMaxReaders,
              "Changing stream max-readers while the game is running may corrupt reader registration." },
            { "SetPUFrequency",      RiskCondition::ChangeFrequency,
              "Changing processing unit frequency while the game is running can cause missed frames." },
            { "RemoveStage",         RiskCondition::RemoveStage,
              "Removing a stage while the game is running may invalidate the active stage reference." },
        };

        RiskReport ReportFor(const RiskEntry& entry)
        {
            RiskReport report{};
            report.condition = entry.condition;
            snprintf(report.description, sizeof(report.description), "%s", entry.description);
            return report;
        }

        const char* CommandTypeName(const ICommand& command)
        {
            if (dynamic_cast<const RemovePUCommand*>(&command))              return "RemovePU";
            if (dynamic_cast<const RemoveModuleCommand*>(&command))          return "RemoveModule";
            if (dynamic_cast<const SetStreamCapacityCommand*>(&command))     return "SetStreamCapacity";
            if (dynamic_cast<const SetStreamMaxReadersCommand*>(&command))   return "SetStreamMaxReaders";
            if (dynamic_cast<const SetPUFrequencyCommand*>(&command))        return "SetPUFrequency";
            if (dynamic_cast<const RemoveStageCommand*>(&command))           return "RemoveStage";
            return nullptr;
        }
    }

    RiskReport RiskAssessor::AssessType(const char* commandType, bool isLiveConnected)
    {
        RiskReport report{};
        report.condition = RiskCondition::None;
        report.description[0] = '\0';

        if (!isLiveConnected || commandType == nullptr)
            return report;

        for (const RiskEntry& entry : kRiskTable)
        {
            if (strcmp(entry.commandType, commandType) == 0)
                return ReportFor(entry);
        }

        return report;
    }

    RiskReport RiskAssessor::Assess(const ICommand& command,
                                    const ManifestEditorState& /*state*/,
                                    bool isLiveConnected)
    {
        return AssessType(CommandTypeName(command), isLiveConnected);
    }

}}} // namespace Dia::ApplicationFlow::Editor
