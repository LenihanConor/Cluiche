// A4 weather debug command sinks: queued (stage queue, applies at Capture) and direct (simulation, applies immediately).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("Sinks", AC 13, 17, 19)
#pragma once

#include "WeatherCommand.h"
#include <DiaCore/Strings/String256.h>

namespace CoW {
namespace Weather {

class WeatherStage;
struct WeatherStateRecord;

}  // namespace Weather
}  // namespace CoW

namespace Draoi {
namespace HexWorld {
namespace Weather {
class WeatherSimulation;
}
}
}

namespace CoW {
namespace Weather {

// Result of applying a command through a sink.
struct SinkResult
{
    bool success = false;
    Dia::Core::Containers::String256 message;

    static SinkResult Ok(const char* msg = "queued, effective at next Capture")
    {
        SinkResult r;
        r.success = true;
        r.message.SetText(msg);
        return r;
    }

    static SinkResult Error(const char* msg)
    {
        SinkResult r;
        r.success = false;
        r.message.SetText(msg);
        return r;
    }
};

// Command sink interface: applies mutation commands (force, wind, state, preset). Find/info/export/cycle are not
// mutations and are not handled by the sink (the command handler queries or cycles directly).
class IWeatherCommandSink
{
public:
    virtual ~IWeatherCommandSink() = default;

    // Apply a mutation command. Returns Ok when queued/applied, Error when refused (invalid, queue full, etc.).
    virtual SinkResult Apply(const WeatherCommand& cmd) = 0;
};

// Queued sink: routes mutations to WeatherStage::Queue* methods. Mutations apply at the next Capture (next weekly step).
// AC 13: effective at next Capture. AC 19: full queue is an error.
class QueuedSink : public IWeatherCommandSink
{
public:
    explicit QueuedSink(WeatherStage& stage) : mStage(stage) {}

    SinkResult Apply(const WeatherCommand& cmd) override;

private:
    WeatherStage& mStage;
};

// Direct sink: applies mutations immediately to a WeatherSimulation& (headless runner, S-2.5 scenario setup).
// AC 17: direct and queued sinks give identical results after the same commands and steps.
class DirectSink : public IWeatherCommandSink
{
public:
    explicit DirectSink(Draoi::HexWorld::Weather::WeatherSimulation& sim) : mSim(sim) {}

    SinkResult Apply(const WeatherCommand& cmd) override;

private:
    Draoi::HexWorld::Weather::WeatherSimulation& mSim;
};

}  // namespace Weather
}  // namespace CoW
