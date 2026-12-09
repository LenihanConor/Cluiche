#pragma once
#include "BundleLoaderFakes.h"
#include <DraoiHexWorldAssetBundle/Testing/FakeBundleFileSource.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>

namespace CoW::Testing {

// A complete bundle (baked terrain, three packs, matching start state) over fakes.
struct BundleLoaderFixture
{
    static constexpr const char* kBakedTerrain = "{\"cells\":[1,2,3]}";

    Draoi::HexWorld::AssetBundle::Testing::FakeBundleFileSource files;
    CallLog log;
    LoggingParticipant terrain{ "t", "", log };
    LoggingParticipant weather{ "w", "pack.w", log };
    LoggingParticipant ecology{ "e", "pack.e", log };
    LoggingParticipant hydro{ "h", "pack.h", log };
    LoggingParticipant start{ "s", "", log };
    Draoi::HexWorld::AssetBundle::ParticipantRegistry registry;
    FakeTerrain terrainSignal;
    FakeEventSink events;
    FakeClock clock;
    std::vector<std::pair<BundleLogLevel, std::string>> logLines;
    BundleLoaderSeams seams;

    static std::string Pack(const char* fmt, const char* extra = "")
    {
        return std::string("{\"format\":\"") + fmt + "\",\"version\":1" + extra + "}";
    }

    // registerMask: skip registering the named kinds by passing them in `skip` (e.g. "wt").
    explicit BundleLoaderFixture(const std::string& skip = "")
    {
        auto reg = [&](char c, Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* p)
        {
            if (skip.find(c) == std::string::npos) registry.Register(p);
        };
        reg('t', &terrain); reg('w', &weather); reg('e', &ecology); reg('h', &hydro); reg('s', &start);
        seams.files = &files;
        seams.registry = &registry;
        seams.kinds.terrain = "t";
        seams.kinds.weather = "w";
        seams.kinds.ecology = "e";
        seams.kinds.hydro = "h";
        seams.kinds.startState = "s";
        seams.bundleFolder = "Worlds";
        seams.terrainTimeoutSeconds = 10;
        seams.readyTimeoutSeconds = 5;
        seams.clock = clock.Fn();
        seams.events = &events;
        seams.log = [this](BundleLogLevel l, const std::string& m) { logLines.emplace_back(l, m); };
        seams.terrain = &terrainSignal;
        AddFullBundle("isle");
    }

    void AddFullBundle(const char* id, const char* weatherExtra = "")
    {
        files.Add(std::string("Worlds/") + id + ".cowworld",
            "{\"format\":\"cow.world_bundle\",\"version\":1,\"displayName\":\"Isle\","
            "\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"weather\":\"Worlds/w.pack\","
            "\"ecology\":\"Worlds/e.pack\",\"hydro\":\"Worlds/h.pack\",\"startState\":\"Worlds/s.state\"}");
        files.Add("Worlds/t.terrain", kBakedTerrain);
        files.Add("Worlds/w.pack", Pack("pack.w", weatherExtra));
        files.Add("Worlds/e.pack", Pack("pack.e", ",\"x\":2"));
        files.Add("Worlds/h.pack", Pack("pack.h", ",\"y\":3"));
        files.Add("Worlds/s.state", "{\"world\":{\"hash\":\"" + HashOfTerrain() + "\"},\"cells\":[]}");
    }

    static std::string HashOfTerrain()
    {
        Json::Value v; Json::Reader r; r.parse(kBakedTerrain, v);
        return Draoi::HexWorld::AssetBundle::WorldContentHash(v);
    }

    int CountLogs(BundleLogLevel level) const
    {
        int n = 0;
        for (const auto& l : logLines) if (l.first == level) ++n;
        return n;
    }
    size_t Count(const char* entry) const
    {
        size_t n = 0;
        for (const auto& e : log.entries) if (e == entry) ++n;
        return n;
    }
    size_t Applies() const
    {
        size_t n = 0;
        for (const auto& e : log.entries) if (e.size() > 6 && e.compare(e.size() - 6, 6, ":Apply") == 0) ++n;
        return n;
    }
};

// Runs Update until the loader stops loading; returns the number of Update calls (capped).
inline int RunToEnd(BundleLoader& loader, BundleLoaderFixture& f, int cap = 200, double tickSeconds = 0.0)
{
    int n = 0;
    while (loader.IsLoading() && n < cap) { f.clock.now += tickSeconds; loader.Update(); ++n; }
    return n;
}

} // namespace CoW::Testing
