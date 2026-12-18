#include "EditorGatewayModule.h"
#include "EditorActionModule.h"
#include "EditorModelModule.h"

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaDebugServer/DebugServer.h>
#include <DiaEditor/Project/ProjectContext.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaObservation/Log/DiaLog.h>

#include <string>
#include <vector>

namespace Cluiche
{
	namespace Editor
	{
		const Dia::Core::StringCRC EditorGatewayModule::kTypeId("EditorGatewayModule");
		const char* const          EditorGatewayModule::kGameName    = "CluicheEditor";
		// The editor has no version file yet; this is the build string reported in GAME_INFO.
		const char* const          EditorGatewayModule::kEditorBuild = "dev";

		EditorGatewayModule::EditorGatewayModule(const Dia::Core::StringCRC& instanceId)
			: Dia::ApplicationFlow::MainModule(instanceId)
			, mActionModuleRef(this, EditorActionModule::kTypeId)
			, mModelRef(this, EditorModelModule::kTypeId)
		{
		}

		EditorGatewayModule::~EditorGatewayModule() = default;

		void EditorGatewayModule::OnConfigure(const char* configJson)
		{
			if (configJson == nullptr || configJson[0] == '\0')
				return;

			Json::Value config;
			Json::Reader reader;
			if (!reader.parse(configJson, config))
			{
				DIA_LOG_WARNING("EditorGateway", "EditorGatewayModule: OnConfigure JSON parse failed, keeping port %u", mPort);
				return;
			}
			if (config.isMember("port"))
			{
				const Json::Value& p = config["port"];
				if (p.isInt() && p.asInt() >= 1 && p.asInt() <= 65535)
					mPort = static_cast<uint16_t>(p.asInt());
				else
					DIA_LOG_WARNING("EditorGateway", "EditorGatewayModule: config 'port' is not a port in 1..65535, keeping %u", mPort);
			}
		}

		GatewayOptions EditorGatewayModule::ReadProcessOptions()
		{
			GatewayOptions options;
			GatewayOptionsFrom(EditorLaunchOptions::Get(), options);
			return options;
		}

		bool EditorGatewayModule::IsListening() const
		{
			return mActive && mServer && mServer->IsServerRunning();
		}

		Dia::ApplicationFlow::StartResult EditorGatewayModule::DoStart()
		{
			const GatewayOptions options = ReadProcessOptions();
			if (!options.automation)
			{
				DIA_LOG_INFO("EditorGateway", "EditorGatewayModule: --automation not set, gateway off (no socket)");
				mActive = false;
				return Dia::ApplicationFlow::StartResult::kReady;
			}

			if (options.portInvalid)
				DIA_LOG_WARNING("EditorGateway", "EditorGatewayModule: --gateway-port is not a port in 1..65535, using %u", mPort);
			else if (options.hasPortOverride)
				mPort = options.port;

			EditorActionModule* actionModule = mActionModuleRef.Get();
			Dia::Editor::EditorActionRegistry* registry = (actionModule != nullptr) ? actionModule->GetRegistry() : nullptr;
			if (registry == nullptr)
				DIA_LOG_ERROR("EditorGateway", "EditorGatewayModule: EditorActionModule not found, no editor actions will be callable");

			mServer.reset(new Dia::DebugServer::DebugServer());
			mGateway.reset(new EditorGateway(*mServer, registry));

			mServer->SetPort(mPort);
			mServer->EnableAutoStart(true);
			mServer->SetGameInfo(kGameName, kEditorBuild);
			if (EditorModelModule* modelModule = mModelRef.Get())
			{
				const Dia::Editor::ProjectContext& project = modelModule->GetModel().GetDiagameProject();
				if (project.diagamePath[0] != '\0')
					mServer->SetDiagamePath(project.diagamePath);
			}
			mServer->SetSimRequestSink(mGateway.get());
			mServer->Start();

			if (!mServer->IsServerRunning())
			{
				DIA_LOG_ERROR("EditorGateway", "EditorGatewayModule: gateway failed to listen on 127.0.0.1:%u", mPort);
			}
			else
			{
				DIA_LOG_INFO("EditorGateway", "EditorGatewayModule: gateway listening on 127.0.0.1:%u", mPort);
			}

			mActive = true;
			mGateway->RebuildAnnouncements();
			return Dia::ApplicationFlow::StartResult::kReady;
		}

		void EditorGatewayModule::DoUpdate(const Dia::SimTime::MainTimeContext& ctx)
		{
			if (!mActive)
				return;

			// Tick receives client commands (editor actions land in the gateway queue); Drain answers them this frame.
			mServer->Tick(ctx.wallClockDt);
			mGateway->Drain();
			// After the drain: plug-in load/unload actions run inside Drain, so the table is replaced only once every
			// in-flight request has been answered. New actions are callable from the next Tick (same frame budget).
			mGateway->RefreshAnnouncementsIfChanged();
		}

		Dia::ApplicationFlow::StopResult EditorGatewayModule::DoStop()
		{
			if (mActive)
			{
				mServer->SetSimRequestSink(nullptr);
				mServer->Stop();
				DIA_LOG_INFO("EditorGateway", "EditorGatewayModule: gateway stopped (port %u)", mPort);
			}
			mGateway.reset();
			mServer.reset();
			mActive = false;
			return Dia::ApplicationFlow::StopResult::kDone;
		}
	}
}

namespace { using EditorGatewayModule_ = Cluiche::Editor::EditorGatewayModule; }
DIA_MODULE(EditorGatewayModule_);
DIA_DESCRIBE(EditorGatewayModule_::kTypeId, "Hosts a localhost DebugServer under --automation so outside tools can call editor actions.");
