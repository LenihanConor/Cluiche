#include <gtest/gtest.h>

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/IApplicationControl.h>
#include <DiaApplicationFlow/Module.h>
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/TypeRegistry.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaCore/CRC/StringCRC.h>

#include <memory>

// Process exit code carried by shutdown: RequestShutdown(int) records it, the first request wins, and
// RequestShutdown() keeps meaning exit code 0. Lets a module fail start-up without any global state.

namespace
{
	using namespace Dia::ApplicationFlow;
	using Dia::Core::StringCRC;

	struct EC_SimpleModule : SimModule
	{
		using SimModule::SimModule;
		static const StringCRC kTypeId;
		StartResult DoStart() override { return StartResult::kReady; }
		void        DoUpdate(const Dia::SimTime::SimTimeContext&) override {}
		StopResult  DoStop() override { return StopResult::kDone; }
	};
	const StringCRC EC_SimpleModule::kTypeId("EC_SimpleModule");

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
		mod.typeId         = EC_SimpleModule::kTypeId;
		mod.startTimeoutMs = 10000.0f;
		mod.stopTimeoutMs  = 5000.0f;
		mod.stages.Add(StringCRC("Boot"));
		pu.modules.Add(mod);

		manifest.processingUnits.Add(pu);
		return manifest;
	}

	class ApplicationExitCodeTest : public ::testing::Test
	{
	protected:
		ApplicationExitCodeTest()
		{
			mRegistry.Register(EC_SimpleModule::kTypeId,
				[](const StringCRC& id) -> Module* { return new EC_SimpleModule(id); });
		}

		void SetUp() override
		{
			Dia::API::Shutdown();
			mManifest = MakeManifest();
			mApp.reset(new Application(mManifest, mRegistry));
			ASSERT_TRUE(mApp->Start());
			for (int i = 0; i < 50; ++i)
				mApp->Update(1.0f / 60.0f);
		}

		void TearDown() override
		{
			if (mApp)
			{
				mApp->RequestShutdown();
				for (int i = 0; i < 100 && mApp->Update(1.0f / 60.0f); ++i) {}
				mApp.reset();
			}
			Dia::API::Shutdown();
		}

		TypeRegistry                  mRegistry;
		ApplicationManifestV3         mManifest;
		std::unique_ptr<Application>  mApp;
	};
}

TEST_F(ApplicationExitCodeTest, DefaultsToZero)
{
	EXPECT_EQ(0, mApp->GetExitCode());
}

TEST_F(ApplicationExitCodeTest, PlainShutdownLeavesZero)
{
	mApp->RequestShutdown();
	EXPECT_EQ(0, mApp->GetExitCode());
}

TEST_F(ApplicationExitCodeTest, ShutdownWithCodeRecordsIt)
{
	static_cast<IApplicationControl*>(mApp.get())->RequestShutdown(3);
	EXPECT_EQ(3, mApp->GetExitCode());
}

TEST_F(ApplicationExitCodeTest, FirstShutdownRequestWins)
{
	static_cast<IApplicationControl*>(mApp.get())->RequestShutdown(2);
	static_cast<IApplicationControl*>(mApp.get())->RequestShutdown(7);
	mApp->RequestShutdown();
	EXPECT_EQ(2, mApp->GetExitCode());
}

TEST_F(ApplicationExitCodeTest, PlainShutdownFirstKeepsZero)
{
	mApp->RequestShutdown();
	static_cast<IApplicationControl*>(mApp.get())->RequestShutdown(5);
	EXPECT_EQ(0, mApp->GetExitCode());
}
