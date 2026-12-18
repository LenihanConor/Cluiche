#pragma once

#include <memory>

namespace Dia
{
	namespace ApplicationFlow { class Application; }
	namespace Automation { class AutomationService; }
	namespace DebugServer { class DebugServer; }
}

namespace Cluiche
{
	namespace Editor
	{
		// The CI-safety wiring of EditorAutomationModule (EAU-006), kept free of the module lifecycle so it can be
		// tested against a small Application and an in-memory DebugServer.
		//
		// Creates the AutomationService, registers the dia.automation.* commands, enables the heartbeat monitor and
		// registers a DebugServer disconnect observer that calls OnDisconnect(). A lost or stalled client therefore
		// requests application shutdown (connection loss primary, heartbeat backup). Navigation hold is NOT enabled.
		class EditorAutomation
		{
		public:
			static constexpr float kDefaultHeartbeatTimeoutSeconds = 30.0f;

			EditorAutomation(Dia::ApplicationFlow::Application& app, Dia::DebugServer::DebugServer& server, float heartbeatTimeoutSeconds);
			~EditorAutomation();

			EditorAutomation(const EditorAutomation&) = delete;
			EditorAutomation& operator=(const EditorAutomation&) = delete;

			// Per frame (main thread), wall-clock seconds.
			void Tick(float wallClockDt);

			Dia::Automation::AutomationService& GetService() { return *mService; }

			// Reads "heartbeat_timeout" (seconds, number > 0) from the module config JSON. Missing, empty, unparseable
			// or out-of-range values give the default (the last two with a Warning log).
			static float ParseHeartbeatTimeout(const char* configJson);

		private:
			static void OnClientDisconnect(void* context, int connId);

			Dia::DebugServer::DebugServer&                      mServer;
			std::unique_ptr<Dia::Automation::AutomationService> mService;
		};
	}
}
