#include "EditorReadinessModule.h"
#include "EditorGatewayModule.h"
#include "EditorViewModule.h"
#include "../EditorLaunchOptions.h"
#include "../EditorReadiness.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <DiaApplicationFlow/IApplicationControl.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Session/SessionManager.h>

namespace Cluiche
{
	namespace Editor
	{
		const Dia::Core::StringCRC EditorReadinessModule::kTypeId("EditorReadinessModule");

		EditorReadinessModule::EditorReadinessModule(const Dia::Core::StringCRC& instanceId)
			: Dia::ApplicationFlow::MainModule(instanceId)
			, mGatewayRef(this, EditorGatewayModule::kTypeId)
			, mViewRef(this, EditorViewModule::kTypeId)
		{
		}

		EditorReadinessModule::~EditorReadinessModule() = default;

		Dia::ApplicationFlow::StartResult EditorReadinessModule::DoStart()
		{
			const EditorLaunchOptions& launch = EditorLaunchOptions::Get();
			if (!launch.Automation())
			{
				DIA_LOG_INFO("EditorReadiness", "EditorReadinessModule: --automation not set, no readiness line");
				return Dia::ApplicationFlow::StartResult::kReady;
			}

			mReporter.reset(new ReadinessReporter(true));
			mStdoutSink.reset(new StdoutReadinessSink());
			mReporter->AddSink(mStdoutSink.get());

			const std::string readyFile = launch.EffectiveReadyFile();
			if (!readyFile.empty())
			{
				mFileSink.reset(new FileReadinessSink(readyFile));
				mReporter->AddSink(mFileSink.get());
			}

			EditorGatewayModule* gateway = mGatewayRef.Get();

			char sessionId[64] = {0};
			Dia::Observation::SessionManager::GetActiveSessionInfo(sessionId, sizeof(sessionId), nullptr, 0);

			ReadinessInfo info;
			info.pid          = static_cast<uint32_t>(GetCurrentProcessId());
			info.gatewayPort  = (gateway != nullptr) ? gateway->GetPort() : launch.EffectiveGatewayPort();
			info.devtoolsPort = launch.EffectiveDevtoolsPort();
			info.session      = sessionId;
			mReporter->SetInfo(info);

			DIA_LOG_INFO("EditorReadiness",
				"EditorReadinessModule: armed pid=%u gateway_port=%u devtools_port=%u session='%s' ready_file='%s'",
				info.pid, static_cast<unsigned>(info.gatewayPort), static_cast<unsigned>(info.devtoolsPort),
				sessionId, readyFile.empty() ? "<none>" : readyFile.c_str());

			if (gateway == nullptr || !gateway->IsListening())
				FailStartup("gateway is not listening (port in use or gateway module missing)");

			return Dia::ApplicationFlow::StartResult::kReady;
		}

		void EditorReadinessModule::FailStartup(const char* reason)
		{
			DIA_LOG_ERROR("EditorReadiness",
				"EditorReadinessModule: start-up failed after %.0f ms (gateway_seen=%d shell_seen=%d): %s",
				mElapsedSeconds * 1000.0f, (int)mLoggedGateway, (int)mLoggedShell, reason);
			if (mReporter && mReporter->Fail(reason))
			{
				if (mReporter->FailedSinkWrites() > 0)
					DIA_LOG_ERROR("EditorReadiness", "EditorReadinessModule: %u sink write(s) of DIA_FAILED failed", mReporter->FailedSinkWrites());
				if (auto* app = GetApplication())
					app->RequestShutdown(1);
			}
		}

		void EditorReadinessModule::DoUpdate(const Dia::SimTime::MainTimeContext& ctx)
		{
			if (!mReporter || mReporter->Done())
				return;

			mElapsedSeconds += ctx.wallClockDt;

			EditorGatewayModule* gateway = mGatewayRef.Get();
			EditorViewModule*    view    = mViewRef.Get();
			const bool listening = (gateway != nullptr) && gateway->IsListening();
			const bool shell     = (view != nullptr) && view->IsShellReady();

			if (listening && !mLoggedGateway)
			{
				mLoggedGateway = true;
				DIA_LOG_INFO("EditorReadiness", "EditorReadinessModule: gateway listening after %.0f ms", mElapsedSeconds * 1000.0f);
			}
			if (shell && !mLoggedShell)
			{
				mLoggedShell = true;
				DIA_LOG_INFO("EditorReadiness", "EditorReadinessModule: shell_ready after %.0f ms", mElapsedSeconds * 1000.0f);
			}

			if (mReporter->Update(listening, shell))
			{
				DIA_LOG_INFO("EditorReadiness", "EditorReadinessModule: DIA_READY printed after %.0f ms", mElapsedSeconds * 1000.0f);
				if (mReporter->FailedSinkWrites() > 0)
					DIA_LOG_ERROR("EditorReadiness", "EditorReadinessModule: %u sink write(s) of DIA_READY failed", mReporter->FailedSinkWrites());
			}
		}

		Dia::ApplicationFlow::StopResult EditorReadinessModule::DoStop()
		{
			mReporter.reset();
			mFileSink.reset();
			mStdoutSink.reset();
			return Dia::ApplicationFlow::StopResult::kDone;
		}
	}
}

namespace { using EditorReadinessModule_ = Cluiche::Editor::EditorReadinessModule; }
DIA_MODULE(EditorReadinessModule_);
DIA_DESCRIBE(EditorReadinessModule_::kTypeId, "Prints the DIA_READY / DIA_FAILED line under --automation once the gateway and UI shell are up.");
