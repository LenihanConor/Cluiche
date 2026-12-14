#include "DiaApplicationFlowEditor/DiaApplicationFlowEditorPlugin.h"
#include <DiaEditor/Plugin/EditorPluginRegistrationMacros.h>
#include <DiaEditor/Plugin/EditorPluginContext.h>
#include <DiaEditor/Plugin/PluginServiceLocator.h>
#include <DiaEditor/UI/WebUIBridge.h>
#include <DiaEditor/AppEditor/AppEditorController.h>
#include <DiaEditor/LiveConnection/GameConnectionManager.h>
#include <DiaEditor/EditorActions/EditorActionDescriptor.h>
#include <DiaEditor/EditorActions/EditorActionRegistryService.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaApplicationFlowEditor/V2/ManifestLoader.h>
#include <DiaApplicationFlowEditor/V2/ManifestSaver.h>
#include <DiaApplicationFlowEditor/V2/ManifestValidator.h>
#include <DiaApplicationFlowEditor/V2/Commands/PUCommands.h>
#include <DiaApplicationFlowEditor/V2/Commands/ModuleCommands.h>
#include <DiaApplicationFlowEditor/V2/Commands/StageCommands.h>
#include <DiaApplicationFlowEditor/V2/Commands/StreamCommands.h>
#include <DiaStreams/OverflowPolicy.h>
#include <string>
#include <cstring>
#include <windows.h>

namespace Dia { namespace Editor {

    static const char* OverflowPolicyToString(Dia::ApplicationFlow::OverflowPolicy policy)
    {
        using OP = Dia::ApplicationFlow::OverflowPolicy;
        switch (policy)
        {
        case OP::kDropNewest: return "drop-newest";
        case OP::kBlock:      return "block";
        case OP::kFailLoud:   return "fail-loud";
        default:              return "drop-oldest";
        }
    }

    static Json::Value BuildManifestStateJson(
        const Dia::ApplicationFlow::Editor::ManifestEditorState& state)
    {
        Json::Value root;
        root["filePath"]    = state.filePath;
        root["isDirty"]     = state.isDirty;
        root["hasManifest"] = state.hasManifest;

        if (!state.hasManifest)
            return root;

        const auto& m = state.manifest;
        Json::Value manifest;
        manifest["version"] = m.version;

        Json::Value stages(Json::arrayValue);
        for (unsigned int i = 0; i < m.stages.Size(); ++i)
        {
            const Dia::ApplicationFlow::StageDeclaration& sd = m.stages[i];
            Json::Value s;
            s["name"]         = sd.name.AsChar();
            s["manifestPath"] = sd.manifestPath.AsCStr();
            s["autoAdvance"]  = sd.autoAdvance;

            Json::Value transitions(Json::arrayValue);
            for (unsigned int t = 0; t < sd.transitions.Size(); ++t)
                transitions.append(sd.transitions[t].AsChar());
            s["transitions"] = transitions;

            stages.append(s);
        }
        manifest["stages"] = stages;

        manifest["initialStage"] = m.initialStage.AsChar();

        Json::Value streams(Json::arrayValue);
        for (unsigned int i = 0; i < m.streams.Size(); ++i)
        {
            const auto& sd = m.streams[i];
            Json::Value s;
            s["id"]             = sd.id.AsChar();
            s["kind"]           = sd.kind.AsChar();
            s["payloadType"]    = sd.payloadType.AsChar();
            s["fromPU"]         = sd.fromPU.AsChar();
            s["toPU"]           = sd.toPU.AsChar();
            s["capacity"]       = sd.capacity;
            s["maxReaders"]     = sd.maxReaders;
            s["multiWriter"]    = sd.multiWriter;
            s["overflow"]       = OverflowPolicyToString(sd.overflowPolicy);
            s["blockTimeoutMs"] = sd.blockTimeoutMs;
            streams.append(s);
        }
        manifest["streams"] = streams;

        Json::Value pus(Json::arrayValue);
        for (unsigned int i = 0; i < m.processingUnits.Size(); ++i)
        {
            const auto& pu = m.processingUnits[i];
            Json::Value p;
            p["instanceId"]      = pu.instanceId.AsChar();
            p["frequencyHz"]     = pu.frequencyHz;
            p["dedicatedThread"] = pu.dedicatedThread;

            Json::Value modules(Json::arrayValue);
            for (unsigned int j = 0; j < pu.modules.Size(); ++j)
            {
                const auto& mod = pu.modules[j];
                Json::Value mod_j;
                mod_j["instanceId"]      = mod.instanceId.AsChar();
                mod_j["typeId"]          = mod.typeId.AsChar();
                mod_j["startTimeoutMs"]  = mod.startTimeoutMs;
                mod_j["stopTimeoutMs"]   = mod.stopTimeoutMs;

                Json::Value modStages(Json::arrayValue);
                for (unsigned int k = 0; k < mod.stages.Size(); ++k)
                    modStages.append(mod.stages[k].AsChar());
                mod_j["stages"] = modStages;

                Json::Value deps(Json::arrayValue);
                for (unsigned int k = 0; k < mod.dependencies.Size(); ++k)
                    deps.append(mod.dependencies[k].AsChar());
                mod_j["dependencies"] = deps;

                Json::Value channels(Json::arrayValue);
                for (unsigned int k = 0; k < mod.channels.Size(); ++k)
                {
                    Json::Value ch;
                    ch["id"]   = mod.channels[k].id.AsChar();
                    ch["role"] = mod.channels[k].role.AsChar();
                    channels.append(ch);
                }
                mod_j["channels"] = channels;

                modules.append(mod_j);
            }
            p["modules"] = modules;
            pus.append(p);
        }
        manifest["processingUnits"] = pus;

        root["manifest"] = manifest;
        return root;
    }

    static const Dia::Core::StringCRC kReqManifestLoad("manifest.load");
    static const Dia::Core::StringCRC kReqManifestSave("manifest.save");
    static const Dia::Core::StringCRC kReqManifestGetState("manifest.getState");
    static const Dia::Core::StringCRC kReqManifestApplyCommand("manifest.applyCommand");
    static const Dia::Core::StringCRC kReqHistoryUndo("history.undo");
    static const Dia::Core::StringCRC kReqHistoryRedo("history.redo");
    static const Dia::Core::StringCRC kReqHistoryGetState("history.getState");
    static const Dia::Core::StringCRC kReqValidationRun("validation.run");
    static const Dia::Core::StringCRC kReqTypesGet("types.get");
    static const Dia::Core::StringCRC kReqTypesRefresh("types.refresh");
    static const Dia::Core::StringCRC kReqRiskCheck("risk.check");
    static const Dia::Core::StringCRC kReqRiskConfirm("risk.confirm");

    DiaApplicationFlowEditorPlugin::DiaApplicationFlowEditorPlugin()
        : EditorPluginBase({
            "Application Flow Editor",
            "2.0",
            "Visual editor for .diaapp v2 manifests with live runtime inspection",
            "dia://plugins/DiaApplicationFlowEditor/index.html",
            LayoutMode::kFullScreen,
            "manifest.dirty",
            "A",
            false
        })
    {
    }

    void DiaApplicationFlowEditorPlugin::OnPluginLoad()
    {
        DIA_TRACE_ZONE("AppFlowEditorOnLoad", Dia::Observation::Trace::Category::kDiaApplicationFlow);

        mGameConnection = GetServices() ? GetServices()->GetService<GameConnectionManager>() : nullptr;

        DIA_LOG_INFO("Editor",
            "DiaApplicationFlowEditorPlugin::OnPluginLoad: bridge=%p gameConnection=%p model=%p",
            GetBridge(), mGameConnection, GetModel());

        mFileWatcher.Start();

        // Read model state before registering handlers so that
        // get_state requests are answered correctly on the first UI poll.
        if (GetModel() != nullptr)
        {
            // Auto-load if a project is already open when plugin loads
            const auto& proj = GetModel()->GetDiagameProject();
            DIA_LOG_INFO("Editor", "AppFlowEditor: OnPluginLoad project check, diagamePath='%s' applicationManifestPath='%s'",
                proj.diagamePath[0] ? proj.diagamePath : "<empty>",
                proj.applicationManifestPath[0] ? proj.applicationManifestPath : "<empty>");
            if (proj.applicationManifestPath[0] != '\0')
            {
                mPendingManifestPath = Dia::Core::Containers::String512(proj.applicationManifestPath);
                Json::Value req;
                req["path"] = proj.applicationManifestPath;
                HandleManifestLoad(req);
            }
        }
        else
        {
            DIA_LOG_WARNING("Editor", "AppFlowEditor: OnPluginLoad — model is null, cannot check project state");
        }

        RegisterHandler(kReqManifestLoad,         [this](const Json::Value& d) { return HandleManifestLoad(d); });
        RegisterHandler(kReqManifestSave,         [this](const Json::Value& d) { return HandleManifestSave(d); });
        RegisterHandler(kReqManifestGetState,     [this](const Json::Value& d) { return HandleManifestGetState(d); });
        RegisterHandler(kReqManifestApplyCommand, [this](const Json::Value& d) { return HandleManifestApplyCommand(d); });
        RegisterHandler(kReqHistoryUndo,          [this](const Json::Value& d) { return HandleHistoryUndo(d); });
        RegisterHandler(kReqHistoryRedo,          [this](const Json::Value& d) { return HandleHistoryRedo(d); });
        RegisterHandler(kReqHistoryGetState,      [this](const Json::Value& d) { return HandleHistoryGetState(d); });
        RegisterHandler(kReqValidationRun,        [this](const Json::Value& d) { return HandleValidationRun(d); });
        RegisterHandler(kReqTypesGet,             [this](const Json::Value& d) { return HandleTypesGet(d); });
        RegisterHandler(kReqTypesRefresh,         [this](const Json::Value& d) { return HandleTypesRefresh(d); });
        RegisterHandler(kReqRiskCheck,            [this](const Json::Value& d) { return HandleRiskCheck(d); });
        RegisterHandler(kReqRiskConfirm,          [this](const Json::Value& d) { return HandleRiskConfirm(d); });

        DualRegisterActions();

        // Register metrics
        {
            auto& reg = Dia::Observation::Metric::MetricRegistry::Instance();
            mMetricLoadMs             = reg.RegisterGauge(Dia::Core::StringCRC("dia.editor.manifest.load_ms"));
            mMetricSaveMs             = reg.RegisterGauge(Dia::Core::StringCRC("dia.editor.manifest.save_ms"));
            mMetricValidationErrors   = reg.RegisterGauge(Dia::Core::StringCRC("dia.editor.validation.error_count"));
            mMetricValidationWarnings = reg.RegisterGauge(Dia::Core::StringCRC("dia.editor.validation.warning_count"));
            mMetricConnectionState    = reg.RegisterGauge(Dia::Core::StringCRC("dia.editor.live.connection_state"));
            mMetricCommandsTotal      = reg.RegisterCounter(Dia::Core::StringCRC("dia.editor.commands.total"));
        }

        DIA_LOG_INFO("Editor", "DiaApplicationFlowEditorPlugin: loaded");
    }

    void DiaApplicationFlowEditorPlugin::OnPluginUnload()
    {
        mFileWatcher.Stop();

        if (mGameConnection != nullptr && mGameConnection->IsConnected())
        {
            mGameConnection->Disconnect();
        }

        if (GetServices() != nullptr)
        {
            Dia::Editor::EditorActionRegistryService* regSvc =
                GetServices()->GetService<Dia::Editor::EditorActionRegistryService>();
            if (regSvc != nullptr && regSvc->GetRegistry() != nullptr)
            {
                regSvc->GetRegistry()->DeregisterActionsForOwner(
                    Dia::Core::StringCRC("DiaApplicationFlowEditorPlugin"));
            }
        }

        mGameConnection = nullptr;

        DIA_LOG_INFO("Editor", "DiaApplicationFlowEditorPlugin: unloaded");
    }

    void DiaApplicationFlowEditorPlugin::OnUpdate(float deltaTime)
    {
        mFileWatcher.Update();

        mIsLiveConnected = (mGameConnection != nullptr && mGameConnection->IsConnected());
    }

    void DiaApplicationFlowEditorPlugin::OnProjectChanged(const ProjectContext& context)
    {
        DIA_LOG_INFO("Editor", "AppFlowEditor: OnProjectChanged fired, applicationManifestPath='%s'",
            context.applicationManifestPath[0] ? context.applicationManifestPath : "<empty>");
        if (context.applicationManifestPath[0] != '\0')
        {
            Json::Value req;
            req["path"] = context.applicationManifestPath;
            // Store path for deferred push — React may not be mounted yet
            mPendingManifestPath = Dia::Core::Containers::String512(context.applicationManifestPath);
            HandleManifestLoad(req);
        }
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleManifestLoad(const Json::Value& data)
    {
        DIA_TRACE_ZONE("ManifestLoad", Dia::Observation::Trace::Category::kDiaApplicationFlow);
        Json::Value result;

        if (!data.isMember("path") || data["path"].asString().empty())
        {
            DIA_LOG_ERROR("Editor", "AppFlowEditor: HandleManifestLoad — no path in request");
            result["ok"]    = false;
            result["error"] = "path required";
            return result;
        }

        const std::string path = data["path"].asString();
        const char* pathCStr   = path.c_str();
        DIA_LOG_INFO("Editor", "AppFlowEditor: HandleManifestLoad loading '%s'", pathCStr);

        LARGE_INTEGER loadFreq, loadStart, loadEnd;
        ::QueryPerformanceFrequency(&loadFreq);
        ::QueryPerformanceCounter(&loadStart);

        auto lr = Dia::ApplicationFlow::Editor::ManifestLoader::Load(pathCStr, mEditorState);

        ::QueryPerformanceCounter(&loadEnd);
        const double loadMs = static_cast<double>(loadEnd.QuadPart - loadStart.QuadPart)
                              * 1000.0 / static_cast<double>(loadFreq.QuadPart);
        if (mMetricLoadMs) mMetricLoadMs->Set(loadMs);

        if (lr.status != Dia::ApplicationFlow::Editor::LoadStatus::Ok)
        {
            result["ok"]    = false;
            result["error"] = lr.errorMessage;
            DIA_LOG_ERROR("Editor", "AppFlowEditor: Manifest load FAILED path='%s' status=%d error='%s'",
                pathCStr, (int)lr.status, lr.errorMessage);
            return result;
        }

        DIA_LOG_INFO("Editor", "Manifest loaded: %s", pathCStr);

        mFileWatcher.ClearAll();
        mFileWatcher.Watch(pathCStr, [this](const char* changedPath, Dia::Core::FileWatchEvent event)
        {
            if (mSuppressFileWatchDuringSave)
                return;
            if (event == Dia::Core::FileWatchEvent::Modified)
            {
                Json::Value notification;
                notification["path"] = changedPath;
                GetBridge()->NotifyUIDataChanged("manifest.externalChange", notification);
            }
        });

        mCommandHistory.Clear();
        mCommandHistory.SetSavePoint();

        GetBridge()->NotifyUIDataChanged("manifest.state", BuildManifestStateJson(mEditorState));

        // Report edit target to AppEditorController so app_editor.get_active_context
        // reflects the loaded manifest.
        if (GetServices() != nullptr)
        {
            Dia::Editor::AppEditorController* ctrl =
                GetServices()->GetService<Dia::Editor::AppEditorController>();
            if (ctrl != nullptr)
            {
                ctrl->SetEditTarget(
                    Dia::Core::StringCRC("manifest"),
                    Dia::Core::StringCRC(pathCStr),
                    pathCStr,
                    false);
                ctrl->SetFocus(Dia::Core::StringCRC("DiaApplicationFlowEditorPlugin"), "app_flow");
            }
        }

        result["ok"] = true;
        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleManifestSave(const Json::Value& /*data*/)
    {
        DIA_TRACE_ZONE("ManifestSave", Dia::Observation::Trace::Category::kDiaApplicationFlow);
        Json::Value result;

        if (!mEditorState.hasManifest)
        {
            result["ok"]    = false;
            result["error"] = "no manifest loaded";
            return result;
        }

        auto vr = Dia::ApplicationFlow::Editor::ManifestValidator::Validate(mEditorState);
        if (vr.HasErrors())
        {
            result["ok"]         = false;
            result["error"]      = "validation errors";
            result["errorCount"] = vr.ErrorCount();
            DIA_LOG_ERROR("Editor", "Save blocked: %d validation errors", vr.ErrorCount());
            return result;
        }

        LARGE_INTEGER saveFreq, saveStart, saveEnd;
        ::QueryPerformanceFrequency(&saveFreq);
        ::QueryPerformanceCounter(&saveStart);

        mSuppressFileWatchDuringSave = true;
        auto sr = Dia::ApplicationFlow::Editor::ManifestSaver::Save(mEditorState);
        mSuppressFileWatchDuringSave = false;

        ::QueryPerformanceCounter(&saveEnd);
        const double saveMs = static_cast<double>(saveEnd.QuadPart - saveStart.QuadPart)
                              * 1000.0 / static_cast<double>(saveFreq.QuadPart);
        if (mMetricSaveMs) mMetricSaveMs->Set(saveMs);

        if (sr.status != Dia::ApplicationFlow::Editor::SaveStatus::Ok)
        {
            result["ok"]    = false;
            result["error"] = sr.errorMessage;
            return result;
        }

        DIA_LOG_INFO("Editor", "Manifest saved: %s", mEditorState.filePath);

        mCommandHistory.SetSavePoint();
        ClearDirty();

        result["ok"] = true;
        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleManifestGetState(const Json::Value& /*data*/)
    {
        Json::Value result;

        DIA_LOG_INFO("Editor", "AppFlowEditor: manifest.getState called, hasManifest=%d pendingPath='%s'",
            (int)mEditorState.hasManifest,
            mPendingManifestPath.IsEmpty() ? "<none>" : mPendingManifestPath.AsCStr());

        // If we have a pending path but the manifest didn't load yet (e.g. file wasn't ready),
        // try loading it now.
        if (!mEditorState.hasManifest && !mPendingManifestPath.IsEmpty())
        {
            DIA_LOG_INFO("Editor", "AppFlowEditor: retrying deferred load of '%s'", mPendingManifestPath.AsCStr());
            Json::Value req;
            req["path"] = mPendingManifestPath.AsCStr();
            HandleManifestLoad(req);
        }

        if (!mEditorState.hasManifest)
        {
            result["ok"]    = false;
            result["error"] = "no manifest loaded";
            DIA_LOG_INFO("Editor", "AppFlowEditor: manifest.getState — still no manifest after retry");
            return result;
        }

        // Push via event AND return in response so React gets it either way
        const Json::Value stateJson = BuildManifestStateJson(mEditorState);
        if (GetBridge()) GetBridge()->NotifyUIDataChanged("manifest.state", stateJson);

        result["ok"]    = true;
        result["state"] = stateJson;
        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleManifestApplyCommand(const Json::Value& data)
    {
        DIA_TRACE_ZONE("ManifestApplyCommand", Dia::Observation::Trace::Category::kDiaApplicationFlow);
        using namespace Dia::ApplicationFlow;
        using namespace Dia::ApplicationFlow::Editor;
        Json::Value result;

        if (!mEditorState.hasManifest)
        {
            result["ok"]    = false;
            result["error"] = "no manifest loaded";
            return result;
        }

        if (!data.isMember("commandType") || !data["commandType"].isString())
        {
            result["ok"]    = false;
            result["error"] = "commandType required";
            return result;
        }

        const std::string cmdType = data["commandType"].asString();
        ICommand* cmd = nullptr;

        // ----- Processing Unit commands -----
        if (cmdType == "AddPU")
        {
            const char* idStr = data.get("instanceId", "").asCString();
            const float freq  = data.get("frequencyHz", 30.0f).asFloat();
            const bool thread = data.get("dedicatedThread", false).asBool();
            cmd = new AddPUCommand(Dia::Core::StringCRC(idStr), freq, thread);
        }
        else if (cmdType == "RemovePU")
        {
            const char* idStr = data.get("instanceId", "").asCString();
            cmd = new RemovePUCommand(Dia::Core::StringCRC(idStr));
        }
        else if (cmdType == "SetPUFrequency")
        {
            const char* idStr = data.get("instanceId", "").asCString();
            const float freq  = data.get("frequencyHz", 30.0f).asFloat();
            cmd = new SetPUFrequencyCommand(Dia::Core::StringCRC(idStr), freq);
        }
        else if (cmdType == "SetPUThread")
        {
            const char* idStr = data.get("instanceId", "").asCString();
            const bool thread = data.get("dedicatedThread", false).asBool();
            cmd = new SetPUThreadCommand(Dia::Core::StringCRC(idStr), thread);
        }
        else if (cmdType == "ReorderPU")
        {
            const char* idStr = data.get("instanceId", "").asCString();
            const int newIdx  = data.get("newIndex", 0).asInt();
            cmd = new ReorderPUCommand(Dia::Core::StringCRC(idStr), newIdx);
        }
        // ----- Module commands -----
        else if (cmdType == "AddModule")
        {
            const char* puId    = data.get("puId", "").asCString();
            const char* instStr = data.get("instanceId", "").asCString();
            const char* typeStr = data.get("typeId", "").asCString();
            cmd = new AddModuleCommand(Dia::Core::StringCRC(puId),
                                       Dia::Core::StringCRC(instStr),
                                       Dia::Core::StringCRC(typeStr));
        }
        else if (cmdType == "RemoveModule")
        {
            const char* puId    = data.get("puId", "").asCString();
            const char* instStr = data.get("instanceId", "").asCString();
            cmd = new RemoveModuleCommand(Dia::Core::StringCRC(puId),
                                          Dia::Core::StringCRC(instStr));
        }
        else if (cmdType == "AddModuleDep")
        {
            const char* puId    = data.get("puId", "").asCString();
            const char* modStr  = data.get("instanceId", "").asCString();
            const char* depStr  = data.get("dependency", "").asCString();
            cmd = new AddModuleDepCommand(Dia::Core::StringCRC(puId),
                                          Dia::Core::StringCRC(modStr),
                                          Dia::Core::StringCRC(depStr));
        }
        else if (cmdType == "RemoveModuleDep")
        {
            const char* puId    = data.get("puId", "").asCString();
            const char* modStr  = data.get("instanceId", "").asCString();
            const char* depStr  = data.get("dependency", "").asCString();
            cmd = new RemoveModuleDepCommand(Dia::Core::StringCRC(puId),
                                             Dia::Core::StringCRC(modStr),
                                             Dia::Core::StringCRC(depStr));
        }
        else if (cmdType == "SetModuleStages")
        {
            const char* puId    = data.get("puId", "").asCString();
            const char* modStr  = data.get("instanceId", "").asCString();
            const Json::Value& stagesArr = data["stages"];
            const unsigned int count = stagesArr.isArray() ? stagesArr.size() : 0u;
            Dia::Core::StringCRC stageIds[64];
            const unsigned int clamped = (count > 64u) ? 64u : count;
            for (unsigned int i = 0; i < clamped; ++i)
            {
                if (stagesArr[i].isString())
                    stageIds[i] = Dia::Core::StringCRC(stagesArr[i].asCString());
            }
            cmd = new SetModuleStagesCommand(Dia::Core::StringCRC(puId),
                                             Dia::Core::StringCRC(modStr),
                                             stageIds, clamped);
        }
        else if (cmdType == "SetModuleStartTimeout")
        {
            const char* puId    = data.get("puId", "").asCString();
            const char* modStr  = data.get("instanceId", "").asCString();
            const float v       = data.get("startTimeoutMs", 0.0f).asFloat();
            cmd = new SetModuleStartTimeoutCommand(Dia::Core::StringCRC(puId),
                                                   Dia::Core::StringCRC(modStr), v);
        }
        else if (cmdType == "SetModuleStopTimeout")
        {
            const char* puId    = data.get("puId", "").asCString();
            const char* modStr  = data.get("instanceId", "").asCString();
            const float v       = data.get("stopTimeoutMs", 0.0f).asFloat();
            cmd = new SetModuleStopTimeoutCommand(Dia::Core::StringCRC(puId),
                                                  Dia::Core::StringCRC(modStr), v);
        }
        else if (cmdType == "AddModuleChannel")
        {
            const char* puId   = data.get("puId", "").asCString();
            const char* modStr = data.get("instanceId", "").asCString();
            const char* sStr   = data.get("streamId", "").asCString();
            const char* role   = data.get("role", "reads").asCString();
            cmd = new AddModuleChannelCommand(Dia::Core::StringCRC(puId),
                                              Dia::Core::StringCRC(modStr),
                                              Dia::Core::StringCRC(sStr),
                                              Dia::Core::StringCRC(role));
        }
        else if (cmdType == "RemoveModuleChannel")
        {
            const char* puId   = data.get("puId", "").asCString();
            const char* modStr = data.get("instanceId", "").asCString();
            const char* sStr   = data.get("streamId", "").asCString();
            const char* role   = data.get("role", "reads").asCString();
            cmd = new RemoveModuleChannelCommand(Dia::Core::StringCRC(puId),
                                                 Dia::Core::StringCRC(modStr),
                                                 Dia::Core::StringCRC(sStr),
                                                 Dia::Core::StringCRC(role));
        }
        // ----- Stage commands -----
        else if (cmdType == "AddStage")
        {
            const char* nameStr = data.get("name", "").asCString();
            const char* mp      = data.get("manifestPath", "").asCString();
            cmd = new AddStageCommand(Dia::Core::StringCRC(nameStr), mp);
        }
        else if (cmdType == "RemoveStage")
        {
            const char* nameStr = data.get("name", "").asCString();
            cmd = new RemoveStageCommand(Dia::Core::StringCRC(nameStr));
        }
        else if (cmdType == "RenameStage")
        {
            const char* oldStr  = data.get("oldName", "").asCString();
            const char* newStr  = data.get("newName", "").asCString();
            cmd = new RenameStageCommand(Dia::Core::StringCRC(oldStr),
                                         Dia::Core::StringCRC(newStr));
        }
        else if (cmdType == "SetStageTrigger")
        {
            const char* nameStr = data.get("name", "").asCString();
            const bool isAuto   = data.get("isAuto", false).asBool();
            cmd = new SetStageTriggerCommand(Dia::Core::StringCRC(nameStr), isAuto);
        }
        else if (cmdType == "AddStageTransition")
        {
            const char* stageStr  = data.get("name", "").asCString();
            const char* targetStr = data.get("target", "").asCString();
            cmd = new AddStageTransitionCommand(Dia::Core::StringCRC(stageStr),
                                                Dia::Core::StringCRC(targetStr));
        }
        else if (cmdType == "RemoveStageTransition")
        {
            const char* stageStr  = data.get("name", "").asCString();
            const char* targetStr = data.get("target", "").asCString();
            cmd = new RemoveStageTransitionCommand(Dia::Core::StringCRC(stageStr),
                                                   Dia::Core::StringCRC(targetStr));
        }
        else if (cmdType == "SetInitialStage")
        {
            const char* nameStr = data.get("name", "").asCString();
            cmd = new SetInitialStageCommand(Dia::Core::StringCRC(nameStr));
        }
        else if (cmdType == "ReorderStage")
        {
            const char* nameStr = data.get("name", "").asCString();
            const int newIdx    = data.get("newIndex", 0).asInt();
            cmd = new ReorderStageCommand(Dia::Core::StringCRC(nameStr), newIdx);
        }
        // ----- Stream commands -----
        else if (cmdType == "AddStream")
        {
            const char* idStr   = data.get("id", "").asCString();
            const char* kindStr = data.get("kind", "").asCString();
            const char* plStr   = data.get("payloadType", "").asCString();
            cmd = new AddStreamCommand(idStr,
                                       Dia::Core::StringCRC(kindStr),
                                       Dia::Core::StringCRC(plStr));
        }
        else if (cmdType == "RemoveStream")
        {
            const char* idStr = data.get("streamId", data.get("id", "").asCString()).asCString();
            cmd = new RemoveStreamCommand(Dia::Core::StringCRC(idStr));
        }
        else if (cmdType == "SetStreamKind")
        {
            const char* idStr = data.get("streamId", "").asCString();
            const char* vStr  = data.get("value", "").asCString();
            cmd = new SetStreamKindCommand(Dia::Core::StringCRC(idStr),
                                           Dia::Core::StringCRC(vStr));
        }
        else if (cmdType == "SetStreamPayload" || cmdType == "SetStreamPayloadType")
        {
            const char* idStr = data.get("streamId", "").asCString();
            const char* vStr  = data.get("value", "").asCString();
            cmd = new SetStreamPayloadCommand(Dia::Core::StringCRC(idStr),
                                              Dia::Core::StringCRC(vStr));
        }
        else if (cmdType == "SetStreamFromPU")
        {
            const char* idStr = data.get("streamId", "").asCString();
            const char* vStr  = data.get("value", "").asCString();
            cmd = new SetStreamFromPUCommand(Dia::Core::StringCRC(idStr),
                                             Dia::Core::StringCRC(vStr));
        }
        else if (cmdType == "SetStreamToPU")
        {
            const char* idStr = data.get("streamId", "").asCString();
            const char* vStr  = data.get("value", "").asCString();
            cmd = new SetStreamToPUCommand(Dia::Core::StringCRC(idStr),
                                           Dia::Core::StringCRC(vStr));
        }
        else if (cmdType == "SetStreamCapacity")
        {
            const char* idStr = data.get("streamId", "").asCString();
            const unsigned int v = data.get("value", 0u).asUInt();
            cmd = new SetStreamCapacityCommand(Dia::Core::StringCRC(idStr), v);
        }
        else if (cmdType == "SetStreamMaxReaders")
        {
            const char* idStr = data.get("streamId", "").asCString();
            const unsigned int v = data.get("value", 0u).asUInt();
            cmd = new SetStreamMaxReadersCommand(Dia::Core::StringCRC(idStr), v);
        }
        else if (cmdType == "SetStreamOverflow")
        {
            const char* idStr = data.get("streamId", "").asCString();
            const char* vStr  = data.get("value", "drop-oldest").asCString();
            const OverflowPolicy p = ParseOverflowPolicy(Dia::Core::StringCRC(vStr));
            cmd = new SetStreamOverflowCommand(Dia::Core::StringCRC(idStr), p);
        }
        else if (cmdType == "SetStreamMultiWriter")
        {
            const char* idStr = data.get("streamId", "").asCString();
            const bool v      = data.get("value", false).asBool();
            cmd = new SetStreamMultiWriterCommand(Dia::Core::StringCRC(idStr), v);
        }
        else
        {
            DIA_LOG_WARNING("Editor", "AppFlowEditor: unknown commandType '%s'", cmdType.c_str());
            result["ok"]    = false;
            result["error"] = "unknown commandType";
            return result;
        }

        if (cmd == nullptr)
        {
            result["ok"]    = false;
            result["error"] = "command construction failed";
            return result;
        }

        DIA_LOG_INFO("Editor", "AppFlowEditor: applyCommand %s", cmdType.c_str());
        if (mMetricCommandsTotal) mMetricCommandsTotal->Inc();
        mCommandHistory.Execute(cmd, mEditorState);
        mEditorState.isDirty = !mCommandHistory.IsAtSavePoint();

        if (mEditorState.isDirty)
            MarkDirty();
        else
            ClearDirty();

        // Keep AppEditorController dirty flag in sync with the manifest.
        if (GetServices() != nullptr)
        {
            Dia::Editor::AppEditorController* ctrl =
                GetServices()->GetService<Dia::Editor::AppEditorController>();
            if (ctrl != nullptr)
                ctrl->SetDirty(mEditorState.isDirty);
        }

        if (GetBridge())
            GetBridge()->NotifyUIDataChanged("manifest.state", BuildManifestStateJson(mEditorState));

        result["ok"]      = true;
        result["canUndo"] = mCommandHistory.CanUndo();
        result["canRedo"] = mCommandHistory.CanRedo();
        result["isDirty"] = mEditorState.isDirty;
        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleHistoryUndo(const Json::Value& /*data*/)
    {
        Json::Value result;

        if (!mCommandHistory.CanUndo())
        {
            result["ok"]      = false;
            result["canUndo"] = false;
            return result;
        }

        DIA_LOG_INFO("Editor", "Undo/Redo command");
        if (mMetricCommandsTotal) mMetricCommandsTotal->Inc();
        mCommandHistory.Undo(mEditorState);
        mEditorState.isDirty = !mCommandHistory.IsAtSavePoint();

        if (mEditorState.isDirty)
            MarkDirty();
        else
            ClearDirty();

        GetBridge()->NotifyUIDataChanged("manifest.state", BuildManifestStateJson(mEditorState));

        result["ok"]      = true;
        result["canUndo"] = mCommandHistory.CanUndo();
        result["canRedo"] = mCommandHistory.CanRedo();
        result["isDirty"] = !mCommandHistory.IsAtSavePoint();
        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleHistoryRedo(const Json::Value& /*data*/)
    {
        Json::Value result;

        if (!mCommandHistory.CanRedo())
        {
            result["ok"]      = false;
            result["canRedo"] = false;
            return result;
        }

        DIA_LOG_INFO("Editor", "Undo/Redo command");
        if (mMetricCommandsTotal) mMetricCommandsTotal->Inc();
        mCommandHistory.Redo(mEditorState);
        mEditorState.isDirty = !mCommandHistory.IsAtSavePoint();

        if (mEditorState.isDirty)
            MarkDirty();
        else
            ClearDirty();

        GetBridge()->NotifyUIDataChanged("manifest.state", BuildManifestStateJson(mEditorState));

        result["ok"]      = true;
        result["canUndo"] = mCommandHistory.CanUndo();
        result["canRedo"] = mCommandHistory.CanRedo();
        result["isDirty"] = !mCommandHistory.IsAtSavePoint();
        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleHistoryGetState(const Json::Value& /*data*/)
    {
        Json::Value result;
        result["ok"]      = true;
        result["canUndo"] = mCommandHistory.CanUndo();
        result["canRedo"] = mCommandHistory.CanRedo();
        result["count"]   = mCommandHistory.GetCount();
        result["isDirty"] = !mCommandHistory.IsAtSavePoint();
        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleValidationRun(const Json::Value& /*data*/)
    {
        DIA_TRACE_ZONE("ManifestValidate", Dia::Observation::Trace::Category::kDiaApplicationFlow);
        Json::Value result;

        if (!mEditorState.hasManifest)
        {
            result["ok"]    = false;
            result["error"] = "no manifest loaded";
            return result;
        }

        auto vr = Dia::ApplicationFlow::Editor::ManifestValidator::Validate(mEditorState);

        if (mMetricValidationErrors)   mMetricValidationErrors->Set(static_cast<double>(vr.ErrorCount()));
        if (mMetricValidationWarnings) mMetricValidationWarnings->Set(static_cast<double>(vr.WarningCount()));

        DIA_LOG_INFO("Editor", "Validation: %d errors, %d warnings", vr.ErrorCount(), vr.WarningCount());

        result["ok"]           = true;
        result["errorCount"]   = vr.ErrorCount();
        result["warningCount"] = vr.WarningCount();

        Json::Value issues(Json::arrayValue);
        for (unsigned int i = 0; i < vr.issues.Size(); ++i)
        {
            const auto& issue = vr.issues[i];
            Json::Value item;
            item["ruleId"]   = static_cast<int>(issue.ruleId);
            item["severity"] = (issue.severity == Dia::ApplicationFlow::Editor::ValidationSeverity::Error)
                               ? "error" : "warning";
            item["message"]  = issue.message;

            const char* kindStr = "";
            switch (issue.targetKind)
            {
                case Dia::ApplicationFlow::Editor::ValidationTargetKind::PU:     kindStr = "pu";     break;
                case Dia::ApplicationFlow::Editor::ValidationTargetKind::Module: kindStr = "module"; break;
                case Dia::ApplicationFlow::Editor::ValidationTargetKind::Stream: kindStr = "stream"; break;
                case Dia::ApplicationFlow::Editor::ValidationTargetKind::None:   kindStr = "";       break;
            }
            item["targetKind"]     = kindStr;
            item["targetPuId"]     = issue.targetPuId;
            item["targetModuleId"] = issue.targetModuleId;
            item["targetStreamId"] = issue.targetStreamId;
            item["suggestedActionLabel"] = issue.suggestedActionLabel;

            if (issue.suggestedCommand.commandType[0] != '\0')
            {
                Json::Value cmd;
                cmd["commandType"] = issue.suggestedCommand.commandType;
                if (issue.suggestedCommand.puId[0])        cmd["puId"]        = issue.suggestedCommand.puId;
                if (issue.suggestedCommand.instanceId[0])  cmd["instanceId"]  = issue.suggestedCommand.instanceId;
                if (issue.suggestedCommand.streamId[0])    cmd["streamId"]    = issue.suggestedCommand.streamId;
                if (issue.suggestedCommand.role[0])        cmd["role"]        = issue.suggestedCommand.role;
                if (issue.suggestedCommand.stagesCSV[0])
                {
                    Json::Value stages(Json::arrayValue);
                    const char* p = issue.suggestedCommand.stagesCSV;
                    char buf[64]; unsigned int bi = 0;
                    while (*p)
                    {
                        if (*p == ',')
                        {
                            buf[bi] = '\0';
                            if (bi > 0) stages.append(Json::Value(buf));
                            bi = 0;
                        }
                        else if (bi + 1 < sizeof(buf))
                        {
                            buf[bi++] = *p;
                        }
                        ++p;
                    }
                    buf[bi] = '\0';
                    if (bi > 0) stages.append(Json::Value(buf));
                    cmd["stages"] = stages;
                }
                item["suggestedCommand"] = cmd;
            }
            else
            {
                item["suggestedCommand"] = Json::nullValue;
            }

            issues.append(item);
        }
        result["issues"] = issues;

        GetBridge()->NotifyUIDataChanged("validation.result", result);
        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleTypesGet(const Json::Value& /*data*/)
    {
        Json::Value result;
        result["ok"] = true;

        Json::Value moduleTypes(Json::arrayValue);
        const auto* mt   = mTypeDiscovery.GetModuleTypes();
        unsigned int mtc = mTypeDiscovery.GetModuleTypeCount();
        for (unsigned int i = 0; i < mtc; ++i)
        {
            Json::Value t;
            t["id"]          = mt[i].typeId.AsChar();
            t["description"] = mt[i].description;
            moduleTypes.append(t);
        }
        result["moduleTypes"] = moduleTypes;

        Json::Value puTypes(Json::arrayValue);
        const auto* pt   = mTypeDiscovery.GetPUTypes();
        unsigned int ptc = mTypeDiscovery.GetPUTypeCount();
        for (unsigned int i = 0; i < ptc; ++i)
        {
            Json::Value t;
            t["id"]          = pt[i].typeId.AsChar();
            t["description"] = pt[i].description;
            puTypes.append(t);
        }
        result["puTypes"] = puTypes;

        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleTypesRefresh(const Json::Value& data)
    {
        std::string typesPath;

        if (data.isMember("path") && !data["path"].asString().empty())
        {
            typesPath = data["path"].asString();
        }
        else if (GetModel() != nullptr)
        {
            // Derive registeredtypes.diaschema from the diagame project path
            const auto& proj = GetModel()->GetDiagameProject();
            if (proj.diagamePath[0] != '\0')
            {
                std::string schemaPath = proj.diagamePath;
                const size_t sep = schemaPath.find_last_of("\\/");
                if (sep != std::string::npos)
                    schemaPath = schemaPath.substr(0, sep + 1) + "registeredtypes.diaschema";
                else
                    schemaPath = "registeredtypes.diaschema";
                typesPath = schemaPath;
            }
        }

        if (!typesPath.empty())
            mTypeDiscovery.LoadFromFile(typesPath.c_str());

        if (!mTypeDiscovery.IsLoaded())
            mTypeDiscovery.LoadFromRegistry();

        return HandleTypesGet(data);
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleRiskCheck(const Json::Value& data)
    {
        Json::Value result;
        result["ok"] = true;

        if (mGameConnection == nullptr || !mGameConnection->IsConnected())
        {
            result["hasRisk"] = false;
            return result;
        }

        static const char* const kRiskyCommands[] = {
            "RemovePU", "RemoveModule",
            "SetStreamCapacity", "SetStreamMaxReaders",
            "SetPUFrequency", "RemoveStage"
        };
        static const char* const kRiskyDescriptions[] = {
            "Removing a processing unit while live may crash the runtime.",
            "Removing a module while live may crash the runtime.",
            "Changing stream capacity while live will cause a runtime reconfiguration.",
            "Changing stream max readers while live will cause a runtime reconfiguration.",
            "Changing PU frequency while live will affect timing of the running simulation.",
            "Removing a stage while live may leave the runtime in an inconsistent state."
        };
        static const unsigned int kRiskyCount =
            sizeof(kRiskyCommands) / sizeof(kRiskyCommands[0]);

        const std::string cmdType = data.isMember("commandType")
                                    ? data["commandType"].asString() : "";

        for (unsigned int i = 0; i < kRiskyCount; ++i)
        {
            if (cmdType == kRiskyCommands[i])
            {
                result["hasRisk"]     = true;
                result["condition"]   = kRiskyCommands[i];
                result["description"] = kRiskyDescriptions[i];
                return result;
            }
        }

        result["hasRisk"] = false;
        return result;
    }

    Json::Value DiaApplicationFlowEditorPlugin::HandleRiskConfirm(const Json::Value& /*data*/)
    {
        Json::Value result;
        result["ok"] = true;
        return result;
    }

    void DiaApplicationFlowEditorPlugin::OnNavigate(const Dia::Core::StringCRC& instanceId)
    {
        DIA_LOG_INFO("Editor", "DiaApplicationFlowEditorPlugin::OnNavigate: instanceId='%s'", instanceId.AsChar());

        if (!GetBridge() || !mEditorState.hasManifest)
        {
            DIA_LOG_WARNING("Editor", "DiaApplicationFlowEditorPlugin::OnNavigate: no bridge or manifest — ignoring");
            return;
        }

        // instanceId is the asset CRC — AsChar() gives back the original string
        // e.g. "stage.my_stage"; extract the name after the first '.'
        const char* idStr = instanceId.AsChar();
        const char* dot = idStr ? strchr(idStr, '.') : nullptr;
        const char* stageName = dot ? dot + 1 : idStr;

        if (!stageName || stageName[0] == '\0')
        {
            DIA_LOG_WARNING("Editor", "DiaApplicationFlowEditorPlugin::OnNavigate: could not extract stage name from '%s'", idStr);
            return;
        }

        DIA_LOG_INFO("Editor", "DiaApplicationFlowEditorPlugin::OnNavigate: navigating to stage '%s'", stageName);

        // Route through AppEditorController so the navigate call is observable, testable,
        // and callable via the Editor Actions Python interface without duplication.
        if (GetServices() != nullptr)
        {
            Dia::Editor::AppEditorController* ctrl =
                GetServices()->GetService<Dia::Editor::AppEditorController>();
            if (ctrl != nullptr)
            {
                ctrl->HandleNavigateTo(Dia::Core::StringCRC("stage"),
                                       Dia::Core::StringCRC(stageName));
                return;
            }
        }

        // Fallback: AppEditorController not available (headless / test context).
        Json::Value payload;
        payload["stageId"] = stageName;
        GetBridge()->NotifyUIDataChanged("app_editor.navigate_to_stage", payload);
    }

    void DiaApplicationFlowEditorPlugin::DualRegisterActions()
    {
        if (GetServices() == nullptr) return;
        Dia::Editor::EditorActionRegistryService* regSvc =
            GetServices()->GetService<Dia::Editor::EditorActionRegistryService>();
        if (regSvc == nullptr || regSvc->GetRegistry() == nullptr) return;
        Dia::Editor::EditorActionRegistry* api = regSvc->GetRegistry();

        // Helper lambda to register a single action descriptor (no params)
        auto reg = [&](const char* name, const char* description, const char* category,
                       Dia::API::CommandEffect effect,
                       Dia::Editor::ActionHandler handler)
        {
            Dia::Editor::EditorActionDescriptor d;
            d.name           = Dia::Core::StringCRC(name);
            d.meta.description = description;
            d.meta.category    = category;
            d.meta.owner       = "DiaApplicationFlowEditorPlugin";
            d.meta.effect      = effect;
            d.dispatchThread = Dia::Editor::DispatchThread::kMainThread;
            d.handler        = std::move(handler);
            api->RegisterAction(d);
        };

        // Helper lambda to register an action descriptor with params
        auto regP = [&](const char* name, const char* description, const char* category,
                        Dia::API::CommandEffect effect,
                        Dia::Editor::ActionHandler handler,
                        const Dia::Editor::EditorActionParam* paramArr, unsigned int paramCount)
        {
            Dia::Editor::EditorActionDescriptor d;
            d.name           = Dia::Core::StringCRC(name);
            d.meta.description = description;
            d.meta.category    = category;
            d.meta.owner       = "DiaApplicationFlowEditorPlugin";
            d.meta.effect      = effect;
            d.dispatchThread = Dia::Editor::DispatchThread::kMainThread;
            d.handler        = std::move(handler);
            d.meta.params     = paramArr;
            d.meta.paramCount = paramCount;
            api->RegisterAction(d);
        };

        // 1. manifest.getState
        reg("manifest.getState",
            "Returns the full current manifest state: file path, dirty flag, and the complete manifest structure (stages, processingUnits, streams, initialStage, version). If no manifest is loaded but a pending path exists (set during project open), retries the load before responding. Use this to read the manifest after load or after applying commands.",
            "manifest",
            Dia::API::CommandEffect::kObserve,
            [this](const Json::Value& d) -> Json::Value { return HandleManifestGetState(d); });

        // 2. history.getState
        reg("history.getState",
            "Returns the current command history state without modifying it. Use before calling history.undo or history.redo to check whether those operations are available.",
            "history",
            Dia::API::CommandEffect::kObserve,
            [this](const Json::Value& d) -> Json::Value { return HandleHistoryGetState(d); });

        // 3. types.get
        reg("types.get",
            "Returns the list of all known module types and processing unit types available to be added to the manifest. Each entry has a typeId and a description. Use typeId values with manifest.applyCommand AddModule and AddPU commands. Types are loaded from registeredtypes.diaschema at plugin load time.",
            "types",
            Dia::API::CommandEffect::kObserve,
            [this](const Json::Value& d) -> Json::Value { return HandleTypesGet(d); });

        // 4. manifest.load
        {
            Dia::Editor::EditorActionParam params[1];
            params[0].name        = "path";
            params[0].type        = "string";
            params[0].required    = true;
            params[0].description = "Absolute path to the .diaapp manifest file to load.";
            regP("manifest.load",
                "Loads a .diaapp manifest from disk into the editor. Parses the file, populates the in-memory manifest state, resets the command history, and starts the file watcher. Call this before any manifest.applyCommand or manifest.save calls. Returns ok=false with an error string if the file is missing, malformed, or fails schema validation.",
                "manifest",
                Dia::API::CommandEffect::kControl,
                [this](const Json::Value& d) -> Json::Value { return HandleManifestLoad(d); },
                params, 1);
        }

        // 5. manifest.save
        reg("manifest.save",
            "Saves the current in-memory manifest state to disk. Runs validation first — if there are any validation errors, the save is blocked and the errors are returned. Clears the dirty flag and resets the command history save point on success. No-op if no manifest is loaded.",
            "manifest",
            Dia::API::CommandEffect::kControl,
            [this](const Json::Value& d) -> Json::Value { return HandleManifestSave(d); });

        // 6. manifest.applyCommand
        {
            Dia::Editor::EditorActionParam params[1];
            params[0].name        = "commandType";
            params[0].type        = "string";
            params[0].required    = true;
            params[0].description = "Command type string — see description for full list.";
            regP("manifest.applyCommand",
                "Executes a structural edit command against the loaded manifest and pushes the updated state to the UI. All commands are undoable via history.undo. Returns ok=true with updated canUndo/canRedo/isDirty flags on success. Use types.get to enumerate valid typeId values for AddModule/AddPU. Use risk.check before risky commands when the editor is live-connected to a running game. Supported commandTypes: AddPU, RemovePU, SetPUFrequency, SetPUThread, ReorderPU, AddModule, RemoveModule, AddModuleDep, RemoveModuleDep, SetModuleStages, SetModuleStartTimeout, SetModuleStopTimeout, AddModuleChannel, RemoveModuleChannel, AddStage, RemoveStage, RenameStage, SetStageTrigger, AddStageTransition, RemoveStageTransition, SetInitialStage, ReorderStage, AddStream, RemoveStream, SetStreamKind, SetStreamPayloadType, SetStreamFromPU, SetStreamToPU, SetStreamCapacity, SetStreamMaxReaders, SetStreamOverflow, SetStreamMultiWriter.",
                "manifest",
                Dia::API::CommandEffect::kControl,
                [this](const Json::Value& d) -> Json::Value { return HandleManifestApplyCommand(d); },
                params, 1);
        }

        // 7. validation.run
        reg("validation.run",
            "Validates the loaded manifest against all structural rules — duplicate IDs, missing dependencies, unreachable stages, stream routing errors. Returns the full issue list with severity, target entity, human-readable message, and an optional suggestedCommand that can be passed directly to manifest.applyCommand to auto-fix the issue. Returns ok=false if no manifest is loaded.",
            "validation",
            Dia::API::CommandEffect::kObserve,
            [this](const Json::Value& d) -> Json::Value { return HandleValidationRun(d); });

        // 8. history.undo
        reg("history.undo",
            "Undoes the last manifest.applyCommand operation. Returns ok=false if there is nothing to undo. On success, pushes the updated manifest state to the UI and returns updated canUndo/canRedo/isDirty flags. Call history.getState first to check canUndo.",
            "history",
            Dia::API::CommandEffect::kControl,
            [this](const Json::Value& d) -> Json::Value { return HandleHistoryUndo(d); });

        // 9. history.redo
        reg("history.redo",
            "Redoes the last undone manifest.applyCommand operation. Returns ok=false if there is nothing to redo. On success, pushes the updated manifest state to the UI and returns updated canUndo/canRedo/isDirty flags. Call history.getState first to check canRedo.",
            "history",
            Dia::API::CommandEffect::kControl,
            [this](const Json::Value& d) -> Json::Value { return HandleHistoryRedo(d); });

        // 10. risk.check
        {
            Dia::Editor::EditorActionParam params[1];
            params[0].name        = "commandType";
            params[0].type        = "string";
            params[0].required    = true;
            params[0].description = "The commandType string you are about to pass to manifest.applyCommand.";
            regP("risk.check",
                "Checks whether a given commandType is considered risky when the editor is live-connected to a running game instance. Returns hasRisk=false if not live-connected or if the command is safe. Returns hasRisk=true with a human-readable description of the risk if the command could destabilise the running process. Call this before manifest.applyCommand for any structural change (RemovePU, RemoveModule, SetStreamCapacity, SetStreamMaxReaders, SetPUFrequency, RemoveStage) when automation is driving a live session.",
                "risk",
                Dia::API::CommandEffect::kObserve,
                [this](const Json::Value& d) -> Json::Value { return HandleRiskCheck(d); },
                params, 1);
        }
    }

}} // namespace Dia::Editor

using namespace Dia::Editor;
REGISTER_EDITOR_PLUGIN(DiaApplicationFlowEditorPlugin, "DiaApplicationFlowEditor")
