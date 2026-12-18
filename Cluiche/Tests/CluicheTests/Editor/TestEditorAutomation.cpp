#include <gtest/gtest.h>

#include <DiaDebugServer/DebugServer.h>
#include <DiaDebugProtocol/DiaDebugProtocol.h>
#include <ApplicationFlow/Modules/EditorAutomation.h>

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/Module.h>
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/TypeRegistry.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaAutomation/AutomationService.h>
#include <DiaCore/CRC/StringCRC.h>

// Editor Automation Safety (EAU-006, AC10): a lost or stalled client shuts the editor down. The wiring class is
// tested against a minimal Application and an in-memory DebugServer (no socket, no window). The module itself is a
// thin shell over it (ModuleRef lookup + OnConfigure) and needs a running editor.

namespace Dia
{
	namespace DebugServer
	{
		// Friend of DebugServer. Must stay token-identical to the definition in TestSimHostedDispatch.cpp (ODR).
		struct DebugServerTestAccess
		{
			static void HandleCommand(DebugServer& s, int connId, const dia::debug::DebugMessage& m) { s.HandleCommand(connId, m); }
			static void HandleConnection(DebugServer& s, int connId, bool connected) { s.HandleConnection(connId, connected); }
			static void Sweep(DebugServer& s) { s.SweepSimTimeouts(); }
		};
	}
}

namespace
{
	using namespace Dia::ApplicationFlow;
	using Cluiche::Editor::EditorAutomation;
	using Dia::Core::StringCRC;
	using Dia::DebugServer::DebugServerTestAccess;

	struct EA_SimpleModule : SimModule
	{
		using SimModule::SimModule;
		static const StringCRC kTypeId;
		StartResult DoStart() override { return StartResult::kReady; }
		void        DoUpdate(const Dia::SimTime::SimTimeContext&) override {}
		StopResult  DoStop() override { return StopResult::kDone; }
	};
	const StringCRC EA_SimpleModule::kTypeId("EA_SimpleModule");

	ApplicationManifestV3 MakeManifest()
	{
		ApplicationManifestV3 manifest;
		manifest.version = 3;

		StageDeclaration boot;
		boot.name = StringCRC("Boot");
		manifest.stages.Add(boot);
		manifest.initialStage = StringCRC("Boot");

		ProcessingUnitDeclaration pu;
		pu.instanceId      = StringCRC("MainPU");
		pu.frequencyHz     = 60.0f;
		pu.dedicatedThread = false;

		ModuleDeclaration mod;
		mod.instanceId     = StringCRC("bootMod");
		mod.typeId         = EA_SimpleModule::kTypeId;
		mod.startTimeoutMs = 10000.0f;
		mod.stopTimeoutMs  = 5000.0f;
		mod.stages.Add(StringCRC("Boot"));
		pu.modules.Add(mod);

		manifest.processingUnits.Add(pu);
		return manifest;
	}

	void DiscardSend(void*, int, const dia::debug::DebugMessage&) {}

	class EditorAutomationTest : public ::testing::Test
	{
	protected:
		EditorAutomationTest()
		{
			mRegistry.Register(EA_SimpleModule::kTypeId,
				[](const StringCRC& id) -> Module* { return new EA_SimpleModule(id); });
		}

		void SetUp() override
		{
			Dia::API::Shutdown();
			mServer.SetSendHook(&DiscardSend, nullptr);
			mManifest = MakeManifest();
			mApp.reset(new Application(mManifest, mRegistry));
			ASSERT_TRUE(mApp->Start());
			for (int i = 0; i < 50; ++i)
				mApp->Update(1.0f / 60.0f);
		}

		void TearDown() override
		{
			mAutomation.reset();
			if (mApp)
			{
				mApp->RequestShutdown();
				for (int i = 0; i < 100 && mApp->Update(1.0f / 60.0f); ++i) {}
				mApp.reset();
			}
			Dia::API::Shutdown();
		}

		TypeRegistry                       mRegistry;
		ApplicationManifestV3              mManifest;
		std::unique_ptr<Application>       mApp;
		Dia::DebugServer::DebugServer      mServer;
		std::unique_ptr<EditorAutomation>  mAutomation;
	};

	// AC10: heartbeat timeout 2 s, no commands sent -> shutdown.
	TEST_F(EditorAutomationTest, HeartbeatExpiryWithNoCommandsRequestsShutdown)
	{
		mAutomation.reset(new EditorAutomation(*mApp, mServer, 2.0f));
		EXPECT_TRUE(mAutomation->GetService().IsHeartbeatEnabled());

		mAutomation->Tick(1.9f);
		EXPECT_FALSE(mApp->IsShuttingDown());
		mAutomation->Tick(0.2f);
		EXPECT_TRUE(mApp->IsShuttingDown());
	}

	// AC10: disconnecting the client -> shutdown.
	TEST_F(EditorAutomationTest, ClientDisconnectRequestsShutdown)
	{
		mAutomation.reset(new EditorAutomation(*mApp, mServer, 30.0f));
		DebugServerTestAccess::HandleConnection(mServer, 7, true);
		EXPECT_FALSE(mApp->IsShuttingDown());

		DebugServerTestAccess::HandleConnection(mServer, 7, false);
		EXPECT_TRUE(mApp->IsShuttingDown());
	}

	TEST_F(EditorAutomationTest, ConnectAloneDoesNotShutDown)
	{
		mAutomation.reset(new EditorAutomation(*mApp, mServer, 30.0f));
		DebugServerTestAccess::HandleConnection(mServer, 7, true);
		mAutomation->Tick(1.0f);
		EXPECT_FALSE(mApp->IsShuttingDown());
	}

	// EAU-006: navigation hold is not enabled (the editor has one stage).
	TEST_F(EditorAutomationTest, NavigationHoldIsNotEnabled)
	{
		mAutomation.reset(new EditorAutomation(*mApp, mServer, 30.0f));
		EXPECT_FALSE(mAutomation->GetService().IsHolding());
	}

	// After destruction the observer is gone: a later disconnect must not touch the freed service.
	TEST_F(EditorAutomationTest, DestroyedWiringNoLongerReactsToDisconnect)
	{
		mAutomation.reset(new EditorAutomation(*mApp, mServer, 30.0f));
		mAutomation.reset();
		DebugServerTestAccess::HandleConnection(mServer, 7, false);
		EXPECT_FALSE(mApp->IsShuttingDown());
	}

	TEST(EditorAutomationConfig, TimeoutDefaultsTo30WhenMissing)
	{
		EXPECT_FLOAT_EQ(EditorAutomation::ParseHeartbeatTimeout(nullptr), 30.0f);
		EXPECT_FLOAT_EQ(EditorAutomation::ParseHeartbeatTimeout(""), 30.0f);
		EXPECT_FLOAT_EQ(EditorAutomation::ParseHeartbeatTimeout("{}"), 30.0f);
	}

	TEST(EditorAutomationConfig, TimeoutReadsHeartbeatTimeoutKey)
	{
		EXPECT_FLOAT_EQ(EditorAutomation::ParseHeartbeatTimeout("{\"heartbeat_timeout\": 2}"), 2.0f);
		EXPECT_FLOAT_EQ(EditorAutomation::ParseHeartbeatTimeout("{\"heartbeat_timeout\": 0.5}"), 0.5f);
	}

	TEST(EditorAutomationConfig, BadTimeoutFallsBackToDefault)
	{
		EXPECT_FLOAT_EQ(EditorAutomation::ParseHeartbeatTimeout("{\"heartbeat_timeout\": 0}"), 30.0f);
		EXPECT_FLOAT_EQ(EditorAutomation::ParseHeartbeatTimeout("{\"heartbeat_timeout\": -3}"), 30.0f);
		EXPECT_FLOAT_EQ(EditorAutomation::ParseHeartbeatTimeout("{\"heartbeat_timeout\": \"fast\"}"), 30.0f);
		EXPECT_FLOAT_EQ(EditorAutomation::ParseHeartbeatTimeout("not json"), 30.0f);
	}
}
