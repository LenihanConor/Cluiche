// Tests for the 10 Editor Actions actions added to DiaApplicationFlowEditorPlugin:
//   manifest.load, manifest.save, manifest.get_state, manifest.apply_command
//   history.undo, history.redo, history.get_state
//   validation.run, types.get
//   (risk.check was replaced by manifest.apply_command riskCheck + actions.check_risk)
//
// These actions are registered via DualRegisterActions() into EditorActionRegistry —
// they are NOT WebUIBridge handlers. Tests call ExecuteAction() on the registry.
// WebUIBridge handler tests are in IntegrationTestApplicationFlowEditorPlugin.cpp.

#include <gtest/gtest.h>
#include <DiaApplicationFlowEditor/DiaApplicationFlowEditorPlugin.h>
#include <DiaEditor/UI/WebUIBridge.h>
#include <DiaEditor/MVC/EditorModel.h>
#include <DiaEditor/Plugin/EditorPluginContext.h>
#include <DiaEditor/EditorActions/EditorActionRegistry.h>
#include <DiaEditor/EditorActions/EditorActionRegistryService.h>
#include <DiaEditor/Plugin/PluginServiceLocator.h>
#include <DiaEditor/EditorActions/EditorActionManifest.h>
#include <DiaEditor/LiveConnection/GameConnectionManager.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

using namespace Dia::Editor;
using namespace Dia::Core;

// ===========================================================================
// Fixture
//
// Wires a real EditorActionRegistry so DualRegisterActions() can register
// the 10 actions. Tests call ExecuteAction() instead of InvokeRequestHandler().
// ===========================================================================

// GameConnectionManager whose live state the test controls (IsConnected is virtual).
class FakeLiveConnection : public GameConnectionManager
{
public:
    bool IsConnected() const override { return mLive; }
    bool mLive = false;
};

class AppFlowEditorRegistryActionsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        mBridge   = new WebUIBridge(nullptr);
        mModel    = new EditorModel();
        mRegistry = new EditorActionRegistry();
        mRegistry->Initialize();
        mRegSvc   = new EditorActionRegistryService(mRegistry);
        mServices = new PluginServiceLocator();
        mServices->RegisterService<EditorActionRegistryService>(mRegSvc);
        mServices->RegisterService<GameConnectionManager>(&mConnection);

        EditorPluginContext ctx;
        ctx.mBridge       = mBridge;
        ctx.mModel        = mModel;
        ctx.mView         = nullptr;
        ctx.mPluginLoader = nullptr;
        ctx.mServices     = mServices;

        mPlugin.OnLoad(ctx);
    }

    void TearDown() override
    {
        mConnection.mLive = false;   // OnUnload would Disconnect() a live connection
        mPlugin.OnUnload();
        mRegistry->Shutdown();
        delete mServices;
        delete mRegSvc;
        delete mRegistry;
        delete mModel;
        delete mBridge;
    }

    Json::Value Execute(const char* action,
                        const Json::Value& data = Json::Value(Json::objectValue))
    {
        return mRegistry->ExecuteAction(Dia::Core::StringCRC(action), data);
    }

    DiaApplicationFlowEditorPlugin  mPlugin;
    FakeLiveConnection              mConnection;
    WebUIBridge*                    mBridge   = nullptr;
    EditorModel*                    mModel    = nullptr;
    EditorActionRegistry*           mRegistry = nullptr;
    EditorActionRegistryService*    mRegSvc   = nullptr;
    PluginServiceLocator*           mServices = nullptr;
};

// ===========================================================================
// Registration — all 10 actions reachable via ExecuteAction (not unknown_action)
// ===========================================================================

TEST_F(AppFlowEditorRegistryActionsTest, ManifestLoad_Registered)
{
    Json::Value r = Execute("manifest.load");
    EXPECT_NE(r.get("reason", "").asString(), "unknown_action");
}

TEST_F(AppFlowEditorRegistryActionsTest, ManifestSave_Registered)
{
    Json::Value r = Execute("manifest.save");
    EXPECT_NE(r.get("reason", "").asString(), "unknown_action");
}

TEST_F(AppFlowEditorRegistryActionsTest, ManifestGetState_Registered)
{
    Json::Value r = Execute("manifest.get_state");
    EXPECT_NE(r.get("reason", "").asString(), "unknown_action");
}

TEST_F(AppFlowEditorRegistryActionsTest, ManifestApplyCommand_Registered)
{
    Json::Value r = Execute("manifest.apply_command");
    EXPECT_NE(r.get("reason", "").asString(), "unknown_action");
}

TEST_F(AppFlowEditorRegistryActionsTest, HistoryUndo_Registered)
{
    Json::Value r = Execute("history.undo");
    EXPECT_NE(r.get("reason", "").asString(), "unknown_action");
}

TEST_F(AppFlowEditorRegistryActionsTest, HistoryRedo_Registered)
{
    Json::Value r = Execute("history.redo");
    EXPECT_NE(r.get("reason", "").asString(), "unknown_action");
}

TEST_F(AppFlowEditorRegistryActionsTest, HistoryGetState_Registered)
{
    Json::Value r = Execute("history.get_state");
    EXPECT_NE(r.get("reason", "").asString(), "unknown_action");
}

TEST_F(AppFlowEditorRegistryActionsTest, ValidationRun_Registered)
{
    Json::Value r = Execute("validation.run");
    EXPECT_NE(r.get("reason", "").asString(), "unknown_action");
}

TEST_F(AppFlowEditorRegistryActionsTest, TypesGet_Registered)
{
    Json::Value r = Execute("types.get");
    EXPECT_NE(r.get("reason", "").asString(), "unknown_action");
}

TEST_F(AppFlowEditorRegistryActionsTest, RiskCheckAndConfirm_NoLongerRegistered)
{
    EXPECT_EQ(Execute("risk.check").get("reason", "").asString(), "unknown_action");
    EXPECT_EQ(Execute("risk.confirm").get("reason", "").asString(), "unknown_action");
    EXPECT_EQ(mRegistry->GetManifest().FindByName(StringCRC("risk.check")), nullptr);
    EXPECT_EQ(mRegistry->GetManifest().FindByName(StringCRC("risk.confirm")), nullptr);
}

// ===========================================================================
// Deregistration — OnUnload removes all 10 from the registry
// ===========================================================================

TEST_F(AppFlowEditorRegistryActionsTest, OnUnload_RemovesAllRegistryActions)
{
    mPlugin.OnUnload();

    static const char* kActions[] = {
        "manifest.load", "manifest.save", "manifest.get_state", "manifest.apply_command",
        "history.undo", "history.redo", "history.get_state",
        "validation.run", "types.get"
    };
    for (const char* action : kActions)
    {
        Json::Value r = Execute(action);
        EXPECT_EQ(r.get("reason", "").asString(), "unknown_action")
            << action << " still registered after OnUnload";
    }

    // Re-load so TearDown doesn't double-unregister
    EditorPluginContext ctx;
    ctx.mBridge   = mBridge;
    ctx.mModel    = mModel;
    ctx.mServices = mServices;
    mPlugin.OnLoad(ctx);
}

// ===========================================================================
// Response shapes — no-manifest-loaded state returns correct structure
// ===========================================================================

TEST_F(AppFlowEditorRegistryActionsTest, ManifestGetState_NoManifest_ReturnsOkFalse)
{
    Json::Value r = Execute("manifest.get_state");
    EXPECT_TRUE(r.isMember("ok"));
    EXPECT_FALSE(r["ok"].asBool());
}

TEST_F(AppFlowEditorRegistryActionsTest, HistoryGetState_ReturnsRequiredShape)
{
    Json::Value r = Execute("history.get_state");
    EXPECT_TRUE(r["ok"].asBool());
    EXPECT_TRUE(r.isMember("canUndo"));
    EXPECT_TRUE(r.isMember("canRedo"));
    EXPECT_TRUE(r.isMember("count"));
    EXPECT_TRUE(r.isMember("isDirty"));
    EXPECT_FALSE(r["canUndo"].asBool());
    EXPECT_FALSE(r["canRedo"].asBool());
}

TEST_F(AppFlowEditorRegistryActionsTest, ValidationRun_NoManifest_ReturnsOkFalse)
{
    Json::Value r = Execute("validation.run");
    EXPECT_TRUE(r.isMember("ok"));
    EXPECT_FALSE(r["ok"].asBool());
}

TEST_F(AppFlowEditorRegistryActionsTest, TypesGet_ReturnsRequiredShape)
{
    Json::Value r = Execute("types.get");
    EXPECT_TRUE(r["ok"].asBool());
    EXPECT_TRUE(r.isMember("moduleTypes"));
    EXPECT_TRUE(r.isMember("puTypes"));
    EXPECT_TRUE(r["moduleTypes"].isArray());
    EXPECT_TRUE(r["puTypes"].isArray());
}

static Json::Value CommandParams(const char* commandType)
{
    Json::Value p(Json::objectValue);
    p["commandType"] = commandType;
    return p;
}

TEST_F(AppFlowEditorRegistryActionsTest, ApplyCommandRisk_RemovePU_Live_Risky)
{
    mConnection.mLive = true;
    Dia::API::CommandRisk r =
        mRegistry->CheckActionRisk(StringCRC("manifest.apply_command"), CommandParams("RemovePU"));
    EXPECT_TRUE(r.risky);
    EXPECT_NE(r.description[0], '\0');
}

TEST_F(AppFlowEditorRegistryActionsTest, ApplyCommandRisk_RemovePU_Offline_NotRisky)
{
    mConnection.mLive = false;
    EXPECT_FALSE(
        mRegistry->CheckActionRisk(StringCRC("manifest.apply_command"), CommandParams("RemovePU")).risky);
}

TEST_F(AppFlowEditorRegistryActionsTest, ApplyCommandRisk_AddModule_Live_NotRisky)
{
    mConnection.mLive = true;
    EXPECT_FALSE(
        mRegistry->CheckActionRisk(StringCRC("manifest.apply_command"), CommandParams("AddModule")).risky);
}

TEST_F(AppFlowEditorRegistryActionsTest, ApplyCommandRisk_MissingOrNonStringCommandType_NotRisky)
{
    mConnection.mLive = true;
    EXPECT_FALSE(
        mRegistry->CheckActionRisk(StringCRC("manifest.apply_command"), Json::Value(Json::objectValue)).risky);
    Json::Value p(Json::objectValue);
    p["commandType"] = 42;
    EXPECT_FALSE(mRegistry->CheckActionRisk(StringCRC("manifest.apply_command"), p).risky);
}

TEST_F(AppFlowEditorRegistryActionsTest, ApplyCommandRisk_ManifestShowsHasRiskCheckAndControlEffect)
{
    const EditorActionEntry* e = mRegistry->GetManifest().FindByName(StringCRC("manifest.apply_command"));
    ASSERT_NE(e, nullptr);
    EXPECT_TRUE(EditorActionEntryToJson(*e)["hasRiskCheck"].asBool());
    EXPECT_EQ(e->GetMeta().effect, Dia::API::CommandEffect::kControl);
    const EditorActionEntry* load = mRegistry->GetManifest().FindByName(StringCRC("manifest.load"));
    ASSERT_NE(load, nullptr);
    EXPECT_EQ(load->GetMeta().effect, Dia::API::CommandEffect::kControl);
}

TEST_F(AppFlowEditorRegistryActionsTest, ActionsCheckRisk_ThroughBuiltIn_Live)
{
    mRegistry->RegisterBuiltinActions();
    mConnection.mLive = true;
    Json::Value args(Json::objectValue);
    args["action"] = "manifest.apply_command";
    args["params"] = CommandParams("RemoveStage");
    Json::Value r = Execute("actions.check_risk", args);
    EXPECT_TRUE(r["risky"].asBool()) << r.toStyledString();
}

TEST_F(AppFlowEditorRegistryActionsTest, HistoryUndo_NothingToUndo_ReturnsOkFalse)
{
    Json::Value r = Execute("history.undo");
    EXPECT_FALSE(r["ok"].asBool());
    EXPECT_TRUE(r.isMember("canUndo"));
    EXPECT_FALSE(r["canUndo"].asBool());
}

TEST_F(AppFlowEditorRegistryActionsTest, HistoryRedo_NothingToRedo_ReturnsOkFalse)
{
    Json::Value r = Execute("history.redo");
    EXPECT_FALSE(r["ok"].asBool());
    EXPECT_TRUE(r.isMember("canRedo"));
    EXPECT_FALSE(r["canRedo"].asBool());
}
