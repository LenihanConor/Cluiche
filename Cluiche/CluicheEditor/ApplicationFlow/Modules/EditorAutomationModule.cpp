#include "EditorAutomationModule.h"
#include "EditorAutomation.h"
#include "EditorGatewayModule.h"

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaDebugServer/DebugServer.h>
#include <DiaObservation/Log/DiaLog.h>

namespace Cluiche
{
	namespace Editor
	{
		const Dia::Core::StringCRC EditorAutomationModule::kTypeId("EditorAutomationModule");

		EditorAutomationModule::EditorAutomationModule(const Dia::Core::StringCRC& instanceId)
			: Dia::ApplicationFlow::MainModule(instanceId)
			, mGatewayRef(this, EditorGatewayModule::kTypeId)
			, mHeartbeatTimeout(EditorAutomation::kDefaultHeartbeatTimeoutSeconds)
		{
		}

		EditorAutomationModule::~EditorAutomationModule() = default;

		void EditorAutomationModule::OnConfigure(const char* configJson)
		{
			mHeartbeatTimeout = EditorAutomation::ParseHeartbeatTimeout(configJson);
		}

		Dia::ApplicationFlow::StartResult EditorAutomationModule::DoStart()
		{
			EditorGatewayModule* gateway = mGatewayRef.Get();
			Dia::DebugServer::DebugServer* server = (gateway != nullptr) ? gateway->GetServer() : nullptr;
			if (server == nullptr)
			{
				DIA_LOG_INFO("EditorAutomation", "EditorAutomationModule: gateway not active (no --automation), automation safety off");
				return Dia::ApplicationFlow::StartResult::kReady;
			}

			auto* app = dynamic_cast<Dia::ApplicationFlow::Application*>(GetApplication());
			if (app == nullptr)
			{
				DIA_LOG_ERROR("EditorAutomation", "EditorAutomationModule: GetApplication() is not a Dia::ApplicationFlow::Application, automation safety off");
				return Dia::ApplicationFlow::StartResult::kReady;
			}

			mAutomation.reset(new EditorAutomation(*app, *server, mHeartbeatTimeout));
			return Dia::ApplicationFlow::StartResult::kReady;
		}

		void EditorAutomationModule::DoUpdate(const Dia::SimTime::MainTimeContext& ctx)
		{
			if (mAutomation)
				mAutomation->Tick(ctx.wallClockDt);
		}

		Dia::ApplicationFlow::StopResult EditorAutomationModule::DoStop()
		{
			// Before the gateway stops (reverse order), so the observer is removed from a live DebugServer.
			mAutomation.reset();
			return Dia::ApplicationFlow::StopResult::kDone;
		}
	}
}

namespace { using EditorAutomationModule_ = Cluiche::Editor::EditorAutomationModule; }
DIA_MODULE(EditorAutomationModule_);
DIA_DESCRIBE(EditorAutomationModule_::kTypeId, "Shuts the editor down when an automation client is lost or stalls (needs --automation).");
