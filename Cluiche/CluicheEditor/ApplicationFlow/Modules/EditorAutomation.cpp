#include "EditorAutomation.h"

#include <DiaApplicationFlow/Application.h>
#include <DiaAutomation/AutomationService.h>
#include <DiaDebugServer/DebugServer.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaObservation/Log/DiaLog.h>

namespace Cluiche
{
	namespace Editor
	{
		EditorAutomation::EditorAutomation(Dia::ApplicationFlow::Application& app, Dia::DebugServer::DebugServer& server, float heartbeatTimeoutSeconds)
			: mServer(server)
			, mService(new Dia::Automation::AutomationService(app))
		{
			mService->RegisterCommands();
			mService->EnableHeartbeatMonitor(heartbeatTimeoutSeconds);
			mServer.AddDisconnectObserver(&EditorAutomation::OnClientDisconnect, this);
			DIA_LOG_INFO("EditorAutomation", "EditorAutomation: enabled, heartbeat timeout %.1fs, shutdown on client disconnect", heartbeatTimeoutSeconds);
		}

		EditorAutomation::~EditorAutomation()
		{
			mServer.RemoveDisconnectObserver(&EditorAutomation::OnClientDisconnect, this);
		}

		void EditorAutomation::Tick(float wallClockDt)
		{
			mService->TickHeartbeat(wallClockDt);
		}

		void EditorAutomation::OnClientDisconnect(void* context, int connId)
		{
			DIA_LOG_WARNING("EditorAutomation", "EditorAutomation: client %d disconnected, requesting editor shutdown", connId);
			static_cast<EditorAutomation*>(context)->mService->OnDisconnect();
		}

		float EditorAutomation::ParseHeartbeatTimeout(const char* configJson)
		{
			if (configJson == nullptr || configJson[0] == '\0')
				return kDefaultHeartbeatTimeoutSeconds;

			Json::Value config;
			Json::Reader reader;
			if (!reader.parse(configJson, config) || !config.isObject())
			{
				DIA_LOG_WARNING("EditorAutomation", "EditorAutomation: OnConfigure JSON parse failed, heartbeat timeout %.1fs", kDefaultHeartbeatTimeoutSeconds);
				return kDefaultHeartbeatTimeoutSeconds;
			}
			if (!config.isMember("heartbeat_timeout"))
				return kDefaultHeartbeatTimeoutSeconds;

			const Json::Value& v = config["heartbeat_timeout"];
			if (v.isNumeric() && v.asDouble() > 0.0)
				return static_cast<float>(v.asDouble());

			DIA_LOG_WARNING("EditorAutomation", "EditorAutomation: config 'heartbeat_timeout' is not a number > 0, using %.1fs", kDefaultHeartbeatTimeoutSeconds);
			return kDefaultHeartbeatTimeoutSeconds;
		}
	}
}
