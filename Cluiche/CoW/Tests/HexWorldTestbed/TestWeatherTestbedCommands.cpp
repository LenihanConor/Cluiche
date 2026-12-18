// WeatherTestbed Stage & World plan row 16 (ACs 9 command path and 22): the sim-hosted `cow.weathertestbed.*` list,
// registered all-or-nothing through SimCommandSet, driven through FakeSimCommandHost and the fake bundle loader.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (commands).
#include <gtest/gtest.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedCommandList.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedModule.h>
#include <Testbeds/WeatherTestbed/Testing/FakeBundleLoader.h>
#include <Shared/Debug/Testing/FakeSimCommandHost.h>
#include <DiaCellLayers/Testing/LogCapture.h>
#include <World/Weather/WeatherModule.h>   // before the debug domain: pulls WorldGenerationModule.h ahead of windows.h
#include <World/Weather/Debug/WeatherDebugDomain.h>

using namespace CoW;
using Dia::Core::StringCRC;

namespace
{
    class ModuleProbe : public WeatherTestbedModule
    {
    public:
        explicit ModuleProbe(const StringCRC& id) : WeatherTestbedModule(id) {}
        void CallStart() { DoStart(); }
        void CallStop() { DoStop(); }
        void CallUpdate()
        {
            Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
            DoUpdate(ctx);
        }
    };

    WeatherTestbedBundleStatus Bundle(const char* id, uint32_t rev, uint64_t hash)
    {
        WeatherTestbedBundleStatus s;
        s.bundleId = id; s.size = "Small"; s.terrainHash = hash; s.revision = rev;
        return s;
    }

    Json::Value Args(const char* action, const char* bundle = nullptr)
    {
        Json::Value a(Json::objectValue);
        if (action != nullptr) { a["action"] = action; }
        if (bundle != nullptr) { a["bundle"] = bundle; }
        return a;
    }

    struct Rig
    {
        Testing::FakeBundleLoader loader;
        ModuleProbe module{ StringCRC("WeatherTestbedCommandsTest") };
        Debug::Testing::FakeSimCommandHost host;
        WeatherTestbedCommandList list{ module };

        Rig()
        {
            loader.AddBundle(Bundle("coast_range", 3, 0xAAAA));
            loader.AddBundle(Bundle("dry_interior", 5, 0xBBBB));
            module.SetBundleLoader(&loader);
            module.SetWeatherReadyProbe([](uint32_t) { return true; });
            module.SetClockMs([]() { return 0.0; });
        }

        bool Registered(const char* name) const
        {
            for (uint32_t i = 0; i < host.regCount; ++i) { if (host.regNames[i] == StringCRC(name)) { return true; } }
            return false;
        }
        bool Unregistered(const char* name) const
        {
            for (uint32_t i = 0; i < host.unregCount; ++i) { if (host.unregNames[i] == StringCRC(name)) { return true; } }
            return false;
        }
    };

    Debug::SimCommandEntry ExtraEntry(const char* name)
    {
        Debug::SimCommandEntry e;
        e.name = name;
        e.kind = Debug::EntryKind::kQuery;
        e.help.meta.description = "extra entry from a later feature";
        e.help.meta.category = "weathertestbed";
        e.handler = [](const Json::Value&) { return Json::Value(Json::objectValue); };
        return e;
    }
}

TEST(WeatherTestbedCommands, RegistersBothNamesWithKindsAndConstants)
{
    Rig r;
    ASSERT_TRUE(r.list.Register(r.host));
    EXPECT_EQ(r.host.regCount, 2u);
    EXPECT_TRUE(r.Registered(WeatherTestbedCommandList::kWorldCommandName));
    EXPECT_TRUE(r.Registered(WeatherTestbedCommandList::kStatusQueryName));
    EXPECT_STREQ(WeatherTestbedCommandList::kWorldCommandName, "cow.weathertestbed.world");
    EXPECT_STREQ(WeatherTestbedCommandList::kStatusQueryName, "cow.weathertestbed.status");
    EXPECT_EQ(r.host.regKinds[0], Debug::EntryKind::kCommand);
    EXPECT_EQ(r.host.regKinds[1], Debug::EntryKind::kQuery);
    EXPECT_TRUE(r.list.IsRegistered());
}

TEST(WeatherTestbedCommands, EveryEntryCarriesHelpAndCategory)
{
    // The fake host drops help, so capture it through a recording host.
    struct HelpHost : public Debug::ISimCommandHost
    {
        bool Take(const Dia::DebugServer::SimHelpInfo& h)
        {
            ok = ok && h.meta.description != nullptr && h.meta.description[0] != 0 && h.meta.category != nullptr
                 && std::string(h.meta.category) == "weathertestbed";
            ++n;
            return true;
        }
        bool RegisterQuery(const StringCRC&, const Dia::DebugServer::SimHelpInfo& h, Handler) override { return Take(h); }
        bool RegisterCommand(const StringCRC&, const Dia::DebugServer::SimHelpInfo& h, Handler) override { return Take(h); }
        bool Unregister(const StringCRC&, Debug::EntryKind) override { return true; }
        bool ok = true;
        uint32_t n = 0;
    } host;
    Rig r;
    ASSERT_TRUE(r.list.Register(host));
    EXPECT_EQ(host.n, 2u);
    EXPECT_TRUE(host.ok);
}

TEST(WeatherTestbedCommands, LoadCommandLoadsAKnownBundle)
{
    Rig r;
    const Json::Value reply = r.list.HandleWorld(Args("load", "dry_interior"));
    EXPECT_TRUE(reply["success"].asBool()) << reply.toStyledString();
    EXPECT_EQ(r.loader.lastRequested, "dry_interior");
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kRequested);
    r.module.CallUpdate();
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    EXPECT_EQ(r.module.GetBundleStatus().bundleId, "dry_interior");
}

TEST(WeatherTestbedCommands, UnknownBundleErrorsWithValidIdsAndChangesNothing)
{
    Rig r;
    ASSERT_TRUE(r.list.HandleWorld(Args("load", "coast_range"))["success"].asBool());
    r.module.CallUpdate();
    ASSERT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);

    const Json::Value reply = r.list.HandleWorld(Args("load", "nope"));
    EXPECT_FALSE(reply["success"].asBool());
    const std::string error = reply["error"].asString();
    EXPECT_NE(error.find("nope"), std::string::npos) << error;
    EXPECT_NE(error.find("coast_range"), std::string::npos) << error;
    EXPECT_NE(error.find("dry_interior"), std::string::npos) << error;
    EXPECT_EQ(r.loader.requestCount, 1u);   // never reached the loader
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kReady);
    EXPECT_EQ(r.module.GetBundleStatus().bundleId, "coast_range");
}

TEST(WeatherTestbedCommands, RefusedLoadWhileInFlightListsValidIds)
{
    Rig r;
    r.loader.pollsToComplete = 5;
    ASSERT_TRUE(r.list.HandleWorld(Args("load", "coast_range"))["success"].asBool());
    const Json::Value reply = r.list.HandleWorld(Args("load", "dry_interior"));
    EXPECT_FALSE(reply["success"].asBool());
    EXPECT_NE(reply["error"].asString().find("in flight"), std::string::npos) << reply["error"].asString();
}

TEST(WeatherTestbedCommands, UnknownOrMissingActionErrors)
{
    Rig r;
    const Json::Value size = r.list.HandleWorld(Args("size", "coast_range"));
    EXPECT_FALSE(size["success"].asBool());
    EXPECT_EQ(size["field"].asString(), "action");
    EXPECT_NE(size["error"].asString().find("size"), std::string::npos);
    EXPECT_FALSE(r.list.HandleWorld(Args(nullptr, "coast_range"))["success"].asBool());
    EXPECT_FALSE(r.list.HandleWorld(Args("load"))["success"].asBool());
    EXPECT_FALSE(r.list.HandleWorld(Json::Value("load"))["success"].asBool());
    EXPECT_EQ(r.loader.requestCount, 0u);
    EXPECT_EQ(r.module.GetBundleState(), WeatherTestbedBundleState::kIdle);
}

TEST(WeatherTestbedCommands, StatusReportsTheFields)
{
    Rig r;
    r.list.SetClockSource([]() {
        WeatherTestbedCommandList::ClockReading c;
        c.valid = true; c.day = 7 * 14; c.hasStepMs = true; c.stepMs = 12.5; c.withinBudget = false;
        return c;
    });
    Json::Value idle = r.list.HandleStatus(Json::Value(Json::objectValue));
    EXPECT_TRUE(idle["success"].asBool());
    EXPECT_EQ(idle["bundleState"].asString(), "Idle");
    EXPECT_EQ(idle["stepMode"].asString(), "Sync");

    ASSERT_TRUE(r.list.HandleWorld(Args("load", "coast_range"))["success"].asBool());
    r.module.CallUpdate();
    const Json::Value s = r.list.HandleStatus(Json::Value(Json::objectValue));
    EXPECT_EQ(s["bundleId"].asString(), "coast_range");
    EXPECT_EQ(s["terrainHash"].asString(), "000000000000aaaa");
    EXPECT_EQ(s["size"].asString(), "Small");
    EXPECT_EQ(s["revision"].asUInt(), 3u);
    EXPECT_EQ(s["bundleState"].asString(), "Ready");
    EXPECT_EQ(s["stepMode"].asString(), "Sync");
    EXPECT_TRUE(s.isMember("worldReadyMs"));
    EXPECT_EQ(s["day"].asUInt64(), 98u);
    EXPECT_EQ(s["week"].asUInt64(), 14u);
    EXPECT_EQ(s["season"].asUInt64(), 1u);   // week 14 is the first week of season 1
    EXPECT_DOUBLE_EQ(s["lastStepMs"].asDouble(), 12.5);
    // Plan row 24 (AC 26): budget and performance label
    EXPECT_TRUE(s.isMember("stepBudgetMs"));
    EXPECT_DOUBLE_EQ(s["stepBudgetMs"].asDouble(), 4.2);
    EXPECT_TRUE(s.isMember("perfLabel"));
    EXPECT_TRUE(s.isMember("withinBudget"));
    EXPECT_TRUE(s["withinBudget"].isBool());
    EXPECT_FALSE(s["withinBudget"].asBool());  // 12.5 ms > 4.2 ms budget
}

TEST(WeatherTestbedCommands, StatusOmitsClockFieldsWithoutAClockSource)
{
    Rig r;
    const Json::Value s = r.list.HandleStatus(Json::Value(Json::objectValue));
    EXPECT_FALSE(s.isMember("day"));
    EXPECT_FALSE(s.isMember("season"));
    EXPECT_FALSE(s.isMember("lastStepMs"));
}

TEST(WeatherTestbedCommands, FailureOfTheSecondEntryLeavesNoneRegistered)
{
    Rig r;
    r.host.failOnNth = 2;
    Dia::CellLayers::Testing::LogCapture log("WorldSim");
    EXPECT_FALSE(r.list.Register(r.host));
    EXPECT_EQ(r.host.regCount, 1u);
    EXPECT_TRUE(r.Unregistered(WeatherTestbedCommandList::kWorldCommandName));   // rolled back
    EXPECT_FALSE(r.list.IsRegistered());
    EXPECT_GE(log.Count(Dia::Observation::Log::LogLevel::kError, WeatherTestbedCommandList::kStatusQueryName), 1u);
}

TEST(WeatherTestbedCommands, ExtraEntryRegistersWithTheList)
{
    Rig r;
    ASSERT_TRUE(r.list.Add(ExtraEntry("cow.weathertestbed.extra")));
    ASSERT_TRUE(r.list.Register(r.host));
    EXPECT_EQ(r.host.regCount, 3u);
    EXPECT_TRUE(r.Registered("cow.weathertestbed.extra"));
    EXPECT_EQ(r.list.RegisteredCount(), 3u);
}

TEST(WeatherTestbedCommands, ExtraEntryFailureRollsBackTheWholeList)
{
    Rig r;
    ASSERT_TRUE(r.list.Add(ExtraEntry("cow.weathertestbed.extra")));
    r.host.failOnNth = 3;
    EXPECT_FALSE(r.list.Register(r.host));
    EXPECT_EQ(r.host.regCount, 2u);
    EXPECT_EQ(r.host.unregCount, 2u);   // both own entries rolled back
    EXPECT_TRUE(r.Unregistered(WeatherTestbedCommandList::kWorldCommandName));
    EXPECT_TRUE(r.Unregistered(WeatherTestbedCommandList::kStatusQueryName));
    EXPECT_FALSE(r.list.IsRegistered());
}

TEST(WeatherTestbedCommands, AddRefusedPastTheSetLimit)
{
    Rig r;
    for (uint32_t i = WeatherTestbedCommandList::kOwnEntryCount; i < Debug::SimCommandSet::kMaxEntries; ++i)
    {
        ASSERT_TRUE(r.list.Add(ExtraEntry("cow.weathertestbed.extra")));
    }
    EXPECT_FALSE(r.list.Add(ExtraEntry("cow.weathertestbed.overflow")));
}

TEST(WeatherTestbedCommands, UnregisterRemovesEverything)
{
    Rig r;
    ASSERT_TRUE(r.list.Add(ExtraEntry("cow.weathertestbed.extra")));
    ASSERT_TRUE(r.list.Register(r.host));
    r.list.Unregister();
    EXPECT_EQ(r.host.unregCount, 3u);
    EXPECT_TRUE(r.Unregistered(WeatherTestbedCommandList::kWorldCommandName));
    EXPECT_TRUE(r.Unregistered(WeatherTestbedCommandList::kStatusQueryName));
    EXPECT_TRUE(r.Unregistered("cow.weathertestbed.extra"));
    EXPECT_FALSE(r.list.IsRegistered());
    r.list.Unregister();   // idempotent
    EXPECT_EQ(r.host.unregCount, 3u);
}

TEST(WeatherTestbedCommands, ModuleWiresTheListThroughASetHost)
{
    Rig r;
    r.module.SetCommandHost(&r.host);
    r.module.CallStart();
    EXPECT_TRUE(r.Registered(WeatherTestbedCommandList::kWorldCommandName));
    EXPECT_TRUE(r.Registered(WeatherTestbedCommandList::kStatusQueryName));
#ifdef DIA_DEBUG
    EXPECT_TRUE(r.Registered("cow.weathertestbed.capture"));   // row 39: the acceptance screenshot command (Debug builds)
    EXPECT_EQ(r.host.regCount, 3u);
#else
    EXPECT_EQ(r.host.regCount, 2u);
#endif
    r.module.CallStop();
    EXPECT_EQ(r.host.unregCount, r.host.regCount);
}
