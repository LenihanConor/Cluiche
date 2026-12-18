#pragma once

#include <DiaApplicationFlow/MainModule.h>
#include <DiaApplicationFlow/ModuleRefV2.h>

#include <memory>

namespace Cluiche
{
	namespace Editor
	{
		class EditorGatewayModule;
		class EditorViewModule;
		class ReadinessReporter;
		class IReadinessSink;

		// Prints the DIA_READY / DIA_FAILED line (automation-launch.md) once the gateway is listening and the React
		// shell has loaded. Inert without --automation. Milestones and failure detail go to the session log.
		//
		// Placed in editor.diaapp on EditorPU AFTER EditorGatewayModule and EditorViewModule.
		class EditorReadinessModule : public Dia::ApplicationFlow::MainModule
		{
		public:
			static const Dia::Core::StringCRC kTypeId;

			explicit EditorReadinessModule(const Dia::Core::StringCRC& instanceId);
			~EditorReadinessModule() override;

			bool IsActive() const { return mReporter != nullptr; }

		protected:
			Dia::ApplicationFlow::StartResult DoStart() override;
			void                              DoUpdate(const Dia::SimTime::MainTimeContext& ctx) override;
			Dia::ApplicationFlow::StopResult  DoStop() override;

		private:
			void FailStartup(const char* reason);

			Dia::ApplicationFlow::ModuleRef<EditorGatewayModule> mGatewayRef;
			Dia::ApplicationFlow::ModuleRef<EditorViewModule>    mViewRef;

			std::unique_ptr<ReadinessReporter>              mReporter;
			std::unique_ptr<IReadinessSink>                 mStdoutSink;
			std::unique_ptr<IReadinessSink>                 mFileSink;

			float mElapsedSeconds   = 0.0f;
			bool  mLoggedGateway    = false;
			bool  mLoggedShell      = false;
		};
	}
}
