#pragma once
// WeatherTestbedCardModel: the pure model behind the WeatherTestbed card (Feature 1, plan row 15). No UI and no module
// reference, so it runs on any thread and in plain tests:
//   - WeatherTestbedCardStats: the published stats struct the card shows (the card never reads module state across threads);
//   - the control-to-command hand-off for the controls the stage owns (mode switch, step-one-week, boundary switch). The card
//     posts exactly these commands and holds no direct call into the module (AC 23).
// Bundle fields are read-only: no world picker, size or scenario control (PD-015 live-only cards).
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (card, AC 3, 23, 24).
#include <Testbeds/WeatherTestbed/WeatherTestbedBundleStatus.h>
#include <DiaObservation/Health/IHealthReporter.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <string>
#include <vector>

namespace CoW {

enum class WeatherTestbedStepMode : uint8_t { kSync, kDeferred };

// The mode as the `cow.worldstep.step set_mode` argument spells it: "sync" or "deferred".
const char* WeatherTestbedStepModeName(WeatherTestbedStepMode mode);

// The weather module's health as the card receives it (status plus the cause text; empty when none).
struct WeatherTestbedHealthInput
{
    Dia::Observation::Health::HealthStatus status = Dia::Observation::Health::HealthStatus::kOK;
    std::string cause;
};

// Everything the card shows, copied on the Sim PU and published whole.
struct WeatherTestbedCardStats
{
    std::string            bundleId;
    std::string            size;
    std::string            terrainHash;   // 16 hex digits; empty when the bundle has no recorded hash
    uint32_t               revision = 0;
    WeatherTestbedStepMode stepMode = WeatherTestbedStepMode::kSync;
    std::string            baselineNote;
    Dia::Observation::Health::HealthStatus healthStatus = Dia::Observation::Health::HealthStatus::kOK;
    std::string            healthCause;   // a Failing status always carries a non-empty cause
};

// One command a control posts. kSimCommand: a sim-hosted command by registered name. kDomainCommand: a debug-domain command
// (`name`) addressed to the domain `domain`.
struct WeatherTestbedCardCommand
{
    enum class Target : uint8_t { kSimCommand, kDomainCommand };
    Target       target = Target::kSimCommand;
    std::string  domain;   // kDomainCommand only
    std::string  name;
    Json::Value  args;
};

enum class WeatherTestbedControl : uint8_t { kModeSwitch, kStepOneWeek, kBoundarySwitch };

struct WeatherTestbedControlHandoff
{
    WeatherTestbedControl control = WeatherTestbedControl::kModeSwitch;
    const char* id = "";
    const char* label = "";
    std::vector<WeatherTestbedCardCommand> commands;   // every command the control can post, over all its inputs
};

namespace WeatherTestbedCardModel
{
    constexpr const char* kDescription = "Weather testbed: bundle, step mode, checks and storms";   // AC 24: <= 80 chars
    constexpr const char* kBaselineNote = "table baseline (no ecology), expected";                 // AC 3: the baseline source text
    constexpr const char* kGameSpeedDomain = "GameSpeed";
    constexpr const char* kBoundaryKey = "boundary.edge_inflow";

    // Copies the last Ready bundle (empty status: empty fields), the step mode and the weather health. Health is passed
    // through verbatim: a Failing weather module shows as Failing with its cause (never masked, and never given a cause the
    // module did not report beyond "unknown").
    WeatherTestbedCardStats Make(const WeatherTestbedBundleStatus& bundle, WeatherTestbedStepMode mode,
                                 const WeatherTestbedHealthInput& health);

    // The control list, one entry per stage-owned control, in card order.
    const std::vector<WeatherTestbedControlHandoff>& Controls();

    // Commands to post, in order. Mode switch: `cow.worldstep.step {action:set_mode, mode}`. Step-one-week: Sync kicks one
    // week then pauses; Deferred advances seven days through the GameSpeed domain. Boundary switch:
    // `cow.weather.params {action:set, key:boundary.edge_inflow, value:0|1}` (effective next committed week).
    std::vector<WeatherTestbedCardCommand> ModeSwitchCommands(WeatherTestbedStepMode target);
    std::vector<WeatherTestbedCardCommand> StepOneWeekCommands(WeatherTestbedStepMode current);
    std::vector<WeatherTestbedCardCommand> BoundarySwitchCommands(bool edgeInflow);
}

} // namespace CoW
