// Integration tests for DiaApplicationFlowEditorPlugin.
//
// Uses a real WebUIBridge(nullptr) + EditorModel — same pattern as all other
// editor plugin integration tests. No mocking required; null UISystem is safe.
//
// Scope: lifecycle (OnLoad/OnUnload), handler registration, and the no-manifest
// state returned by manifest.get_state. Full preload round-trips (loading a real
// .diaapp from disk) are covered by TestManifestLoader.cpp + the pipeline tests.

#include <gtest/gtest.h>
#include <DiaApplicationFlowEditor/DiaApplicationFlowEditorPlugin.h>
#include <DiaEditor/UI/WebUIBridge.h>
#include <DiaEditor/MVC/EditorModel.h>
#include <DiaEditor/Plugin/EditorPluginContext.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>
#include <cstdio>
#include <string>

using namespace Dia::Editor;
using namespace Dia::Core;

// ===========================================================================
// Fixture
// ===========================================================================

class AppFlowEditorPluginTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		mBridge = new WebUIBridge(nullptr);
		mModel  = new EditorModel();

		EditorPluginContext ctx;
		ctx.mBridge       = mBridge;
		ctx.mModel        = mModel;
		ctx.mView         = nullptr;
		ctx.mPluginLoader = nullptr;
		ctx.mServices     = nullptr;

		mPlugin.OnLoad(ctx);
	}

	void TearDown() override
	{
		mPlugin.OnUnload();
		delete mModel;
		delete mBridge;
	}

	Json::Value Invoke(const char* command,
	                   const Json::Value& data = Json::Value(Json::objectValue))
	{
		return mBridge->InvokeRequestHandler(StringCRC(command), data);
	}

	DiaApplicationFlowEditorPlugin  mPlugin;
	WebUIBridge*                    mBridge = nullptr;
	EditorModel*                    mModel  = nullptr;
};

// ===========================================================================
// Lifecycle — null inputs don't crash
// ===========================================================================

TEST(AppFlowEditorPluginLifecycle, OnLoad_NullBridge_DoesNotCrash)
{
	DiaApplicationFlowEditorPlugin plugin;
	EditorPluginContext ctx;
	ctx.mBridge   = nullptr;
	ctx.mModel    = nullptr;
	ctx.mServices = nullptr;
	EXPECT_NO_FATAL_FAILURE(plugin.OnLoad(ctx));
	EXPECT_NO_FATAL_FAILURE(plugin.OnUnload());
}

TEST(AppFlowEditorPluginLifecycle, OnLoad_NullModel_DoesNotCrash)
{
	WebUIBridge bridge(nullptr);
	DiaApplicationFlowEditorPlugin plugin;
	EditorPluginContext ctx;
	ctx.mBridge   = &bridge;
	ctx.mModel    = nullptr;
	ctx.mServices = nullptr;
	EXPECT_NO_FATAL_FAILURE(plugin.OnLoad(ctx));
	EXPECT_NO_FATAL_FAILURE(plugin.OnUnload());
}

// ===========================================================================
// Lifecycle — all handlers registered on OnLoad
// ===========================================================================

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_ManifestLoad)
{
	EXPECT_FALSE(Invoke("manifest.load").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_ManifestSave)
{
	EXPECT_FALSE(Invoke("manifest.save").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_ManifestGetState)
{
	EXPECT_FALSE(Invoke("manifest.get_state").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_ManifestApplyCommand)
{
	EXPECT_FALSE(Invoke("manifest.apply_command").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_HistoryUndo)
{
	EXPECT_FALSE(Invoke("history.undo").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_HistoryRedo)
{
	EXPECT_FALSE(Invoke("history.redo").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_HistoryGetState)
{
	EXPECT_FALSE(Invoke("history.get_state").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_ValidationRun)
{
	EXPECT_FALSE(Invoke("validation.run").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_TypesGet)
{
	EXPECT_FALSE(Invoke("types.get").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_HandlerRegistered_TypesRefresh)
{
	EXPECT_FALSE(Invoke("types.refresh").isNull());
}

TEST_F(AppFlowEditorPluginTest, OnLoad_RiskHandlersNotRegistered)
{
	// Replaced by the manifest.apply_command riskCheck + actions.check_risk.
	EXPECT_TRUE(Invoke("risk.check").isNull());
	EXPECT_TRUE(Invoke("risk.confirm").isNull());
}


// ===========================================================================
// Lifecycle — OnUnload removes all handlers
// ===========================================================================

TEST_F(AppFlowEditorPluginTest, OnUnload_RemovesAllHandlers)
{
	mPlugin.OnUnload();

	EXPECT_TRUE(Invoke("manifest.load").isNull());
	EXPECT_TRUE(Invoke("manifest.save").isNull());
	EXPECT_TRUE(Invoke("manifest.get_state").isNull());
	EXPECT_TRUE(Invoke("manifest.apply_command").isNull());
	EXPECT_TRUE(Invoke("history.undo").isNull());
	EXPECT_TRUE(Invoke("history.redo").isNull());
	EXPECT_TRUE(Invoke("history.get_state").isNull());
	EXPECT_TRUE(Invoke("validation.run").isNull());
	EXPECT_TRUE(Invoke("types.get").isNull());
	EXPECT_TRUE(Invoke("types.refresh").isNull());
	EXPECT_TRUE(Invoke("risk.check").isNull());
	EXPECT_TRUE(Invoke("risk.confirm").isNull());

	// Re-load so TearDown doesn't double-unregister
	EditorPluginContext ctx;
	ctx.mBridge   = mBridge;
	ctx.mModel    = mModel;
	ctx.mServices = nullptr;
	mPlugin.OnLoad(ctx);
}

// ===========================================================================
// manifest.get_state — no manifest loaded
// ===========================================================================

TEST_F(AppFlowEditorPluginTest, ManifestGetState_NoManifestLoaded_ReturnsOkFalse)
{
	Json::Value r = Invoke("manifest.get_state");
	EXPECT_FALSE(r["ok"].asBool());
}

TEST_F(AppFlowEditorPluginTest, ManifestGetState_NoManifestLoaded_HasErrorField)
{
	Json::Value r = Invoke("manifest.get_state");
	EXPECT_TRUE(r.isMember("error"));
	EXPECT_FALSE(r["error"].asString().empty());
}

// ===========================================================================
// manifest.load — missing path returns error, not null
// ===========================================================================

TEST_F(AppFlowEditorPluginTest, ManifestLoad_MissingPath_ReturnsError)
{
	Json::Value r = Invoke("manifest.load");
	EXPECT_FALSE(r.isNull());
	EXPECT_FALSE(r["ok"].asBool());
	EXPECT_TRUE(r.isMember("error"));
}

TEST_F(AppFlowEditorPluginTest, ManifestLoad_EmptyPath_ReturnsError)
{
	Json::Value data;
	data["path"] = "";
	Json::Value r = Invoke("manifest.load", data);
	EXPECT_FALSE(r["ok"].asBool());
}

TEST_F(AppFlowEditorPluginTest, ManifestLoad_NonexistentFile_ReturnsError)
{
	Json::Value data;
	data["path"] = "nonexistent_xyz.diaapp";
	Json::Value r = Invoke("manifest.load", data);
	EXPECT_FALSE(r["ok"].asBool());
}

// ===========================================================================
// history.get_state — returns valid shape with no manifest loaded
// ===========================================================================

TEST_F(AppFlowEditorPluginTest, HistoryGetState_NoManifest_ReturnsShape)
{
	Json::Value r = Invoke("history.get_state");
	EXPECT_FALSE(r.isNull());
	EXPECT_TRUE(r["ok"].asBool());
	EXPECT_TRUE(r.isMember("canUndo"));
	EXPECT_TRUE(r.isMember("canRedo"));
	EXPECT_FALSE(r["canUndo"].asBool());
	EXPECT_FALSE(r["canRedo"].asBool());
}


// ===========================================================================
// manifest.apply_command AddStage � strings must survive the Json::Value
// temporary returned by get() (regression: dangling asCString() pointers)
// ===========================================================================

TEST_F(AppFlowEditorPluginTest, ApplyCommand_AddStage_NameAndManifestPathRoundTripThroughGetState)
{
	const std::string path = "AppFlowEditorPluginTest_AddStage.diaapp";
	{
		FILE* f = nullptr;
		ASSERT_EQ(fopen_s(&f, path.c_str(), "wb"), 0);
		const char* body =
			"{\"version\": 3,"
			" \"stages\": [{\"name\": \"Boot\", \"transitions\": [], \"auto_advance\": false}],"
			" \"initial_stage\": \"Boot\", \"streams\": [],"
			" \"processing_units\": [{\"instance_id\": \"MainPU\", \"frequency_hz\": 30.0,"
			" \"dedicated_thread\": false, \"modules\": []}]}";
		fputs(body, f);
		fclose(f);
	}

	Json::Value loadData;
	loadData["path"] = path;
	Json::Value loadR = Invoke("manifest.load", loadData);
	ASSERT_TRUE(loadR["ok"].asBool());

	Json::Value cmd;
	cmd["commandType"]  = "AddStage";
	cmd["name"]         = "Credits_LongerStageName";
	cmd["manifestPath"] = "stages/credits_longer_path.diastage";
	Json::Value applyR = Invoke("manifest.apply_command", cmd);
	EXPECT_TRUE(applyR["ok"].asBool());

	Json::Value state = Invoke("manifest.get_state");
	ASSERT_TRUE(state["ok"].asBool());
	const Json::Value& stages = state["state"]["manifest"]["stages"];
	ASSERT_EQ(stages.size(), 2u);
	EXPECT_EQ(stages[1]["name"].asString(), "Credits_LongerStageName");
	EXPECT_EQ(stages[1]["manifestPath"].asString(), "stages/credits_longer_path.diastage");

	std::remove(path.c_str());
}
