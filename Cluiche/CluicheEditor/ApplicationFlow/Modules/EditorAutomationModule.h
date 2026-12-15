#pragma once

#include <DiaApplicationFlow/MainModule.h>
#include <DiaApplicationFlow/ModuleRefV2.h>

#include <memory>

namespace Cluiche
{
	namespace Editor
	{
		class EditorAutomation;
		class EditorGatewayModule;

		// CI safety for automation runs (EAU-006): a lost or stalled test client shuts the editor down.
		//
		// Inert unless the gateway is active (--automation, EAU-002; this module reuses the gateway's parsed result
		// rather than re-parsing the command line). Config: "heartbeat_timeout" (seconds, default 30).
		//
		// Placed in editor.diaapp on EditorPU AFTER EditorGatewayModule.
		class EditorAutomationModule : public Dia::ApplicationFlow::MainModule
		{
		public:
			static const Dia::Core::StringCRC kTypeId;

			explicit EditorAutomationModule(const Dia::Core::StringCRC& instanceId);
			~EditorAutomationModule() override;

			void OnConfigure(const char* configJson) override;

			bool  IsActive() const { return mAutomation != nullptr; }
			float GetHeartbeatTimeout() const { return mHeartbeatTimeout; }

		protected:
			Dia::ApplicationFlow::StartResult DoStart() override;
			void                              DoUpdate(const Dia::SimTime::MainTimeContext& ctx) override;
			Dia::ApplicationFlow::StopResult  DoStop() override;

		private:
			Dia::ApplicationFlow::ModuleRef<EditorGatewayModule> mGatewayRef;
			std::unique_ptr<EditorAutomation>                    mAutomation;
			float                                                mHeartbeatTimeout;
		};
	}
}
