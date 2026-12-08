#pragma once

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/ISection.h>
#include <Shared/CoWCalendar.h>

#include <cstdint>
#include <functional>

namespace CoW {
class GameSpeedControllerModule;
class WorldStepModule;
}

namespace CoW { namespace DebugSections {

// How far a "step" command advances a paused game.
enum class ClockStepUnit : uint8_t { Day, Week, Season, Year };

const char* ClockStepUnitName(ClockStepUnit unit);

// One frame of clock state, read on SimPU. Week/season/year are derived from `day` by the section.
struct ClockSnapshot
{
    uint64_t    day = 0;
    SpeedTier   speedTier = SpeedTier::Paused;
    PauseSource pauseSource = PauseSource::None;
    bool        paused = true;
    float       timeScale = 0.0f;
};

// Sync/Deferred world-step mode. kUnavailable = the stage has no WorldStepModule.
enum class ClockStepMode : uint8_t { kUnavailable, kSync, kDeferred };

// Plain read/command interface of the clock section. Any empty function means "not available":
// an empty `read` renders an unavailable section, an empty command function makes that command a logged no-op.
struct ClockSource
{
    std::function<ClockSnapshot()>      read;
    std::function<ClockStepMode()>      readMode;       // empty = kUnavailable
    std::function<bool(SpeedTier)>      requestSpeed;   // same call as GameSpeedDebugDomain (RequestSpeed)
    std::function<bool(ClockStepUnit)>  step;           // paused-only manual advance by unit
    std::function<bool(bool deferred)>  setDeferred;    // WorldStepModule::SetDeferred
};

// Shared `clock` section (AC 6). Rows: date, day, dayOfWeek, week, season, year, paused, pauseSource, speed,
// speedTier, timeScale, mode. Commands:
//   pause                          -> requestSpeed(Paused)
//   speed {value: 0..4}            -> requestSpeed(tier)   (same range check as GameSpeedDebugDomain)
//   step  {unit?: day|week|season|year}  -> step(unit), default day
//   mode  {mode: sync|deferred}    -> setDeferred(...)
class ClockSection : public Dia::VisualDebugger::ISection
{
public:
    static constexpr const char* kId = "clock";

    explicit ClockSection(ClockSource source);

    // Wires the real owners. `worldStep` may be null (mode row reads "unavailable", mode command is a no-op).
    // `step` is supplied by the caller because GameSpeedControllerModule has no public manual-advance call.
    ClockSection(GameSpeedControllerModule& gameSpeed, WorldStepModule* worldStep, std::function<bool(ClockStepUnit)> step = {});

    Dia::Core::StringCRC GetId() const override { return Dia::Core::StringCRC(kId); }
    const char* GetDisplayName() const override { return "Clock"; }
    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;

private:
    ClockSource mSource;
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
