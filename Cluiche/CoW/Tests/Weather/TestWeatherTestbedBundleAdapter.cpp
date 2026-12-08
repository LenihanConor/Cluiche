// WeatherTestbed Feature 1, plan row 32 (AC 4 and AC 21, real half): the real adapter over HexWorldAssetBundleModule's
// in-process API, driven through the module's own test fixture (BundleLoaderFixture) and the real HexWorldAssetBundleApi,
// session hint and InitialBundlePicker. No private substitute for the bundle module.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (bundle load, status, session hint).
#include "pch.h"
#include <gtest/gtest.h>

#include <Modules/WeatherTestbed/WeatherTestbedModule.h>
#include <Modules/WeatherTestbed/HexWorldBundleLoaderAdapter.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleApi.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>
#include <Modules/Weather/WeatherModule.h>   // before anything that pulls windows.h

using namespace CoW;
using namespace CoW::Testing;
using Dia::Core::StringCRC;

namespace
{
    Json::Value TerrainCapture()
    {
        Json::Value v(Json::objectValue);
        v["source"] = "baked:Worlds/t.terrain";
        v["id"] = "t";
        v["hash"] = "00ff00ff00ff00ff";
        v["size"] = "Small";
        return v;
    }

    class ModuleProbe : public WeatherTestbedModule
    {
    public:
        explicit ModuleProbe(const StringCRC& id) : WeatherTestbedModule(id) {}
        void CallStart() { DoStart(); }
        void CallUpdate()
        {
            Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
            DoUpdate(ctx);
        }
    };

    struct Rig
    {
        BundleLoaderFixture f;
        BundleLoader loader;
        HexWorldAssetBundleApi api;
        FakeSessionFiles files;
        FakeClock clock;
        std::vector<std::string> hintWarnings;
        SessionHint hint;
        bool apiAvailable = true;
        HexWorldBundleLoaderAdapter adapter;
        ModuleProbe module{ StringCRC("WeatherTestbedAdapterTest") };

        Rig()
            : loader(f.seams)
            , api(loader, f.registry, f.seams.kinds)
            , hint(files, clock.Fn(), [this](bool warning, const std::string& m) { if (warning) { hintWarnings.push_back(m); } })
            , adapter([this]() -> IHexWorldAssetBundleApi* { return apiAvailable ? &api : nullptr; },
                      [this]() -> SessionHint* { return &hint; })
        {
            f.terrain.SetCapture(TerrainCapture());
            module.SetBundleLoader(&adapter);
            module.SetWeatherReadyProbe([](uint32_t) { return true; });   // readiness comes from the adapter's participants
        }
        void Pump() { RunToEnd(loader, f); }
    };
}

TEST(WeatherTestbedBundleAdapter, LoadSuccessMapsStatusFields)
{
    Rig r;
    std::string err;
    ASSERT_TRUE(r.adapter.RequestLoad("isle", err)) << err;
    WeatherTestbedBundleStatus s;
    EXPECT_EQ(WeatherTestbedLoadPoll::kPending, r.adapter.Poll(s, err));
    r.Pump();
    ASSERT_EQ(WeatherTestbedLoadPoll::kLoaded, r.adapter.Poll(s, err));
    EXPECT_EQ("isle", s.bundleId);
    EXPECT_EQ("Small", s.size);
    EXPECT_EQ(0x00ff00ff00ff00ffull, s.terrainHash);
    EXPECT_EQ(7u, s.revision);
}

TEST(WeatherTestbedBundleAdapter, FailureMapsTheModulesReason)
{
    Rig r;
    std::string err;
    ASSERT_TRUE(r.adapter.RequestLoad("no_such_bundle", err));
    r.Pump();
    WeatherTestbedBundleStatus s;
    ASSERT_EQ(WeatherTestbedLoadPoll::kFailed, r.adapter.Poll(s, err));
    EXPECT_FALSE(err.empty());
    EXPECT_EQ(r.loader.LastError(), err);
}

TEST(WeatherTestbedBundleAdapter, RefusedRequestCarriesTheModulesReason)
{
    Rig r;
    std::string err;
    ASSERT_TRUE(r.adapter.RequestLoad("isle", err));
    std::string busy;
    EXPECT_FALSE(r.adapter.RequestLoad("isle", busy));
    EXPECT_EQ("a bundle is loading", busy);
}

TEST(WeatherTestbedBundleAdapter, ModuleUnavailableRefusesAndIsNeverReady)
{
    Rig r;
    r.apiAvailable = false;
    std::string err;
    EXPECT_FALSE(r.adapter.RequestLoad("isle", err));
    EXPECT_FALSE(err.empty());
    WeatherTestbedBundleStatus s;
    EXPECT_EQ(WeatherTestbedLoadPoll::kFailed, r.adapter.Poll(s, err));
    EXPECT_FALSE(r.adapter.IsWorldReady(7));
}

TEST(WeatherTestbedBundleAdapter, ReadyOnlyAfterParticipantsReadyForTheRevision)
{
    Rig r;
    ASSERT_TRUE(r.module.LoadBundle("isle"));
    r.Pump();
    r.f.ecology.SetNotReadyCalls(1);   // after the load itself: the module's gate must still wait on the participants
    r.module.CallUpdate();   // loaded (revision 7); ecology participant not ready yet
    EXPECT_EQ(WeatherTestbedBundleState::kRequested, r.module.GetBundleState());
    EXPECT_TRUE(r.module.GetBundleStatus().bundleId.empty());
    r.module.CallUpdate();   // participants caught up
    EXPECT_EQ(WeatherTestbedBundleState::kReady, r.module.GetBundleState());
    EXPECT_EQ("isle", r.module.GetBundleStatus().bundleId);
    EXPECT_EQ(7u, r.module.GetBundleStatus().revision);
}

TEST(WeatherTestbedBundleAdapter, FailedLoadKeepsThePreviousBundle)
{
    Rig r;
    ASSERT_TRUE(r.module.LoadBundle("isle"));
    r.Pump();
    r.module.CallUpdate();
    ASSERT_EQ(WeatherTestbedBundleState::kReady, r.module.GetBundleState());
    ASSERT_TRUE(r.module.LoadBundle("no_such_bundle"));
    r.Pump();
    r.module.CallUpdate();
    EXPECT_EQ(WeatherTestbedBundleState::kFailed, r.module.GetBundleState());
    EXPECT_EQ(r.loader.LastError(), r.module.GetLastBundleError());
    EXPECT_EQ("isle", r.module.GetBundleStatus().bundleId);
}

TEST(WeatherTestbedBundleAdapter, FreshSessionHintBeatsTheConfiguredBundle)
{
    Rig r;
    r.clock.now = 10.0;
    r.hint.Write("from_hint", "stage");
    r.clock.now = 20.0;
    EXPECT_EQ("from_hint", r.adapter.ResolveInitialBundle("coast_range"));
    EXPECT_TRUE(r.hintWarnings.empty());
}

TEST(WeatherTestbedBundleAdapter, AbsentHintUsesTheConfiguredBundle)
{
    Rig r;
    EXPECT_EQ("coast_range", r.adapter.ResolveInitialBundle("coast_range"));
    EXPECT_TRUE(r.hintWarnings.empty());
}

TEST(WeatherTestbedBundleAdapter, InvalidHintWarnsAndUsesTheConfiguredBundle)
{
    Rig r;
    r.files.files[kSessionHintPath] = "garbage";
    EXPECT_EQ("coast_range", r.adapter.ResolveInitialBundle("coast_range"));
    ASSERT_EQ(1u, r.hintWarnings.size());
    EXPECT_EQ(0u, r.files.files.count(kSessionHintPath));   // deleted by the reader
}

TEST(WeatherTestbedBundleAdapter, StartRequestsTheHintedBundleInsteadOfTheDefault)
{
    Rig r;
    r.clock.now = 10.0;
    r.hint.Write("isle", "stage");
    r.clock.now = 20.0;
    r.module.CallStart();
    EXPECT_EQ("isle", r.module.GetRequestedBundleId());
}

TEST(WeatherTestbedBundleAdapter, StartWithNoHintRequestsTheDefault)
{
    Rig r;
    r.module.CallStart();
    EXPECT_EQ(std::string(WeatherTestbedModule::kDefaultBundleId), r.module.GetRequestedBundleId());
}
