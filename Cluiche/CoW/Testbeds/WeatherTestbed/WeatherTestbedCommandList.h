#pragma once
// WeatherTestbedCommandList: the WeatherTestbed's sim-hosted names (`cow.weathertestbed.*`), registered through the kit's
// SimCommandSet as ONE all-or-nothing list. A later feature adds its own entries with Add() before Register; they register
// and roll back together with the two below. Handlers run on SimPU and read the module's state directly.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (commands, AC 9 and 22).
#include <Shared/Debug/SimCommandSet.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <functional>
#include <vector>

namespace CoW {

class WeatherTestbedModule;

class WeatherTestbedCommandList
{
public:
    static constexpr const char* kWorldCommandName = "cow.weathertestbed.world";
    static constexpr const char* kStatusQueryName = "cow.weathertestbed.status";
    static constexpr const char* kCategory = "weathertestbed";
    static constexpr const char* kOwner = "WeatherTestbedModule";
    static const uint32_t kOwnEntryCount = 2;

    // The world step's clock, when it has one. `hasStepMs`: the world step has a last step duration to report.
    // `withinBudget`: the last step was within the 4.2 ms budget (only valid if hasStepMs is true).
    struct ClockReading
    {
        bool valid = false;
        uint64_t day = 0;
        bool hasStepMs = false;
        double stepMs = 0.0;
        bool withinBudget = true;   // only valid when hasStepMs is true
    };
    using ClockSource = std::function<ClockReading()>;

    explicit WeatherTestbedCommandList(WeatherTestbedModule& module) : mModule(module) {}
    WeatherTestbedCommandList(const WeatherTestbedCommandList&) = delete;
    WeatherTestbedCommandList& operator=(const WeatherTestbedCommandList&) = delete;

    // Unset: the status reply omits day, week, season and step_ms.
    void SetClockSource(ClockSource source) { mClock = std::move(source); }
    // The shared world view's status (plan row 39); the status reply carries it under "view". Unset: no "view" key.
    using ViewSource = std::function<Json::Value()>;
    void SetViewSource(ViewSource source) { mView = std::move(source); }
    // The scenario host's status (rows 16 and 18); the status reply carries it under "scenarios". Unset or empty: no key.
    void SetScenarioSource(ViewSource source) { mScenarios = std::move(source); }

    // Extension point: an extra entry registered (and rolled back) with the list. Takes effect on the next Register; the
    // entry's help strings and params must outlive the list. Refused (false) past SimCommandSet::kMaxEntries in total.
    bool Add(const Debug::SimCommandEntry& entry);

    // Registers own and added entries all-or-nothing. False: nothing is left registered (SimCommandSet logs the entry).
    bool Register(Debug::ISimCommandHost& host);
    void Unregister() { mSet.UnregisterAll(); }
    bool IsRegistered() const { return mSet.Count() > 0; }
    uint32_t RegisteredCount() const { return mSet.Count(); }

    // The handlers (what the registered names call; tests call them directly).
    Json::Value HandleWorld(const Json::Value& args);
    Json::Value HandleStatus(const Json::Value& args);

private:
    WeatherTestbedModule& mModule;
    ClockSource mClock;
    ViewSource mView;
    ViewSource mScenarios;
    std::vector<Debug::SimCommandEntry> mExtra;
    Debug::SimCommandSet mSet;
};

} // namespace CoW
