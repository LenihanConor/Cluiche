#pragma once
// Fakes for the scenario runner: world source, command sink, clock, view and walk targets. They record what was asked.
#include <Shared/Scenarios/ScenarioRunner.h>

#include <map>
#include <string>
#include <vector>

namespace CoW {
namespace Scenarios {
namespace Testing {

struct FakeWorldSource : public IWorldSource
{
    std::string current;
    bool        ready = false;
    bool        failRequest = false;
    bool        failed = false;
    std::string failedWhy;
    std::vector<std::string> requests;

    std::string CurrentWorld() const override { return current; }
    bool IsReady() const override { return ready; }
    bool Request(const std::string& world, std::string& error) override
    {
        requests.push_back(world);
        if (failRequest) { error = "bundle '" + world + "' not found"; return false; }
        current = world;
        ready = false;   // loads over time; the test flips `ready`
        return true;
    }
    bool HasFailed(std::string& why) const override { why = failedWhy; return failed; }
};

struct FakeSink : public IScenarioCommandSink
{
    struct Call { std::string command; Json::Value args; };
    std::vector<Call> calls;
    int         failOnCall = 0;      // 1-based: that call returns false
    std::string failError = "refused";

    bool Execute(const std::string& command, const Json::Value& args, std::string& error) override
    {
        calls.push_back({ command, args });
        if (failOnCall != 0 && static_cast<int>(calls.size()) == failOnCall) { error = failError; return false; }
        return true;
    }
};

struct FakeClock : public IClockControl
{
    int pauses = 0;
    void Pause() override { ++pauses; }
};

struct FakeView : public IViewControl
{
    std::vector<std::string> layers;                    // ShowLayer calls, in order
    std::map<std::string, bool> overlays;               // last state per overlay
    int restores = 0;

    void ShowLayer(const std::string& id) override { layers.push_back(id); }
    void SetOverlay(const std::string& id, bool on) override { overlays[id] = on; }
    void RestoreDefaults() override { ++restores; }
};

struct FakeWalkTargets : public IWalkTargets
{
    std::map<std::string, ViewTarget> targets;

    FakeWalkTargets()
    {
        targets["wind"] = { ViewTargetKind::Overlay, "weather.wind" };
        targets["precipitation"] = { ViewTargetKind::Layer, "weather.precipitation" };
        targets["moisture"] = { ViewTargetKind::Layer, "weather.moisture" };
    }
    bool Resolve(const std::string& id, ViewTarget& out) const override
    {
        auto it = targets.find(id);
        if (it == targets.end()) { return false; }
        out = it->second;
        return true;
    }
    std::vector<std::string> OverlayViewIds() const override
    {
        std::vector<std::string> ids;
        for (const auto& kv : targets) { if (kv.second.kind == ViewTargetKind::Overlay) { ids.push_back(kv.second.viewId); } }
        return ids;
    }
};

} // namespace Testing
} // namespace Scenarios
} // namespace CoW
