// deploy-and-aliases row 11: alias resolution at module start, the Info alias line, the Error for a missing
// `world` alias, and the locator metrics. Uses a fake alias lookup, not the real PathStore.
#include "pch.h"
#include <gtest/gtest.h>

#include <DiaObservation/Log/ISink.h>
#include <DiaObservation/Log/LogEntry.h>
#include <DiaObservation/Log/Logger.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <Modules/HexWorldAssetBundle/AssetLocator.h>
#include <Modules/HexWorldAssetBundle/AssetLocatorWiring.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleMetrics.h>
#include <Modules/HexWorldAssetBundle/Testing/AssetLocatorFakes.h>

#include <map>
#include <string>
#include <vector>

namespace
{
    using Dia::Observation::Log::LogLevel;

    class Sink : public Dia::Observation::Log::ISink
    {
    public:
        void OnLogEntry(const Dia::Observation::Log::LogEntry& e) override { entries.push_back({ e.level, e.message }); }
        const char* GetName() const override { return "AssetLocatorModuleWiringSink"; }
        std::vector<std::pair<LogLevel, std::string>> entries;
    };

    struct Capture
    {
        Capture()
        {
            auto& l = Dia::Observation::Log::Logger::Instance();
            l.RegisterThreadBuffer();
            l.RegisterSink(&sink);
        }
        ~Capture()
        {
            auto& l = Dia::Observation::Log::Logger::Instance();
            l.FlushSync();
            l.UnregisterSink(&sink);
            l.UnregisterThreadBuffer();
        }
        const std::vector<std::pair<LogLevel, std::string>>& Entries()
        {
            Dia::Observation::Log::Logger::Instance().FlushSync();
            return sink.entries;
        }
        bool Has(LogLevel level, const std::string& needle)
        {
            for (const auto& e : Entries()) if (e.first == level && e.second.find(needle) != std::string::npos) return true;
            return false;
        }
        Sink sink;
    };

    CoW::AliasLookup Lookup(std::map<std::string, std::string> aliases)
    {
        return [aliases](const char* name, std::string& path) {
            auto it = aliases.find(name);
            if (it == aliases.end()) return false;
            path = it->second;
            return true;
        };
    }
    bool AllDirsExist(const std::string&) { return true; }
    bool NoDirsExist(const std::string&) { return false; }

    uint64_t Metric(const char* name)
    {
        auto* c = Dia::Observation::Metric::MetricRegistry::Instance().FindCounter(Dia::Core::StringCRC(name));
        return c ? c->Value() : 0;
    }
}

TEST(TestAssetLocatorModuleWiring, WorldAndSourceBothResolved)
{
    Capture cap;
    const CoW::LocatorAliasSet s = CoW::ResolveLocatorAliases(Lookup({ { "world", "./global/world" }, { "source", "C:/Assets/CoW/" } }), &AllDirsExist);
    EXPECT_TRUE(s.worldPresent);
    EXPECT_TRUE(s.sourcePresent);
    EXPECT_EQ(s.world, "./global/world");
    EXPECT_EQ(s.source, "C:/Assets/CoW");
    EXPECT_TRUE(cap.Has(LogLevel::kInfo, "source present: yes"));
    EXPECT_FALSE(cap.Has(LogLevel::kError, "WAS"));
}

TEST(TestAssetLocatorModuleWiring, NoSourceAliasIsDeployedOnly)
{
    Capture cap;
    const CoW::LocatorAliasSet s = CoW::ResolveLocatorAliases(Lookup({ { "world", "./global/world" } }), &AllDirsExist);
    EXPECT_TRUE(s.worldPresent);
    EXPECT_FALSE(s.sourcePresent);
    EXPECT_TRUE(s.source.empty());
    EXPECT_TRUE(cap.Has(LogLevel::kInfo, "source present: no"));
}

TEST(TestAssetLocatorModuleWiring, NonexistentSourceRootIsTreatedAsAbsent)
{
    Capture cap;
    const CoW::LocatorAliasSet s = CoW::ResolveLocatorAliases(Lookup({ { "world", "./global/world" }, { "source", "C:/nope" } }), &NoDirsExist);
    EXPECT_TRUE(s.worldPresent);
    EXPECT_FALSE(s.sourcePresent);
    EXPECT_TRUE(cap.Has(LogLevel::kInfo, "source present: no"));
}

TEST(TestAssetLocatorModuleWiring, MissingWorldLogsError)
{
    Capture cap;
    const CoW::LocatorAliasSet s = CoW::ResolveLocatorAliases(Lookup({ { "source", "C:/Assets/CoW" } }), &AllDirsExist);
    EXPECT_FALSE(s.worldPresent);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "world"));
}

TEST(TestAssetLocatorModuleWiring, MetricsMoveOnReadByOriginListAndMiss)
{
    CoW::FakeAssetFileSystem fs;
    fs.AddFile("S/Global/a.json", "src");
    fs.AddFile("W/b.json", "dep");
    CoW::AssetLocator loc(fs, "S", "W");
    CoW::AssetLocatorCounters counters;
    loc.SetCounters(&counters);
    CoW::BundleLoaderCounters loaderCounters;
    CoW::HexWorldAssetBundleMetrics metrics(loaderCounters);
    metrics.SetLocatorCounters(&counters);
    metrics.Publish();
    const uint64_t s0 = Metric("cow.worldbundle.reads_source"), d0 = Metric("cow.worldbundle.reads_deployed");
    const uint64_t l0 = Metric("cow.worldbundle.lists"), m0 = Metric("cow.worldbundle.misses");

    std::string text;
    EXPECT_TRUE(loc.Read("a.json", text));
    EXPECT_TRUE(loc.Read("b.json", text));
    EXPECT_FALSE(loc.Read("c.json", text));
    CoW::AssetList list;
    loc.List("Packs", ".json", list);
    metrics.Publish();

    EXPECT_EQ(counters.readsSource, 1u);
    EXPECT_EQ(counters.readsDeployed, 1u);
    EXPECT_EQ(counters.misses, 1u);
    EXPECT_EQ(counters.lists, 1u);
    EXPECT_EQ(Metric("cow.worldbundle.reads_source") - s0, 1u);
    EXPECT_EQ(Metric("cow.worldbundle.reads_deployed") - d0, 1u);
    EXPECT_EQ(Metric("cow.worldbundle.lists") - l0, 1u);
    EXPECT_EQ(Metric("cow.worldbundle.misses") - m0, 1u);
}
