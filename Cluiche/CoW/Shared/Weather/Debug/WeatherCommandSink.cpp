// A4 weather debug command sinks (Feature 5).
#include "WeatherCommandSink.h"

#include <Shared/Weather/WeatherStage.h>
#include <Shared/Weather/WeatherStateRecord.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

namespace CoW {
namespace Weather {

SinkResult QueuedSink::Apply(const WeatherCommand& cmd)
{
    using Draoi::HexWorld::Weather::WeatherForcing;

    switch (cmd.kind)
    {
        case WeatherCommandKind::ForceStorm:
        case WeatherCommandKind::ForceHighPressure:
        case WeatherCommandKind::ForceRain:
        case WeatherCommandKind::WindSet:
        {
            // Build forcings and queue each one
            WeatherForcing forcings[4];   // max 2 for storm/high_pressure, 1 for rain/wind
            const uint32_t count = BuildForcingsFromCommand(cmd, forcings, 4);
            for (uint32_t i = 0; i < count; ++i)
            {
                if (!mStage.QueueForcing(forcings[i]))
                {
                    return SinkResult::Error("mutation queue full or invalid forcing");
                }
            }
            return SinkResult::Ok("queued, effective at next Capture");
        }
        case WeatherCommandKind::WindSetRegion:
        {
            // Build one forcing and queue it as a region forcing with the resolved cells
            WeatherForcing forcing;
            forcing.kind = Draoi::HexWorld::Weather::ForcingKind::WindOverride;
            forcing.value = cmd.radians;
            forcing.value2 = cmd.speed;
            forcing.weeksRemaining = 0;   // until cleared
            if (!mStage.QueueRegionForcing(forcing, cmd.resolvedCells))
            {
                return SinkResult::Error("mutation queue full or invalid region forcing");
            }
            return SinkResult::Ok("queued, effective at next Capture");
        }
        case WeatherCommandKind::WindClear:
        {
            if (!mStage.QueueClearWindOverrides())
            {
                return SinkResult::Error("mutation queue full");
            }
            return SinkResult::Ok("queued, effective at next Capture");
        }
        case WeatherCommandKind::StateImport:
        {
            // State import: requires a decoded WeatherStateRecord (not done here; the command handler decodes).
            // For now return an error; the handler will call QueueStateReplace directly.
            return SinkResult::Error("state import not yet supported by sink (handler does it directly)");
        }
        case WeatherCommandKind::LoadPreset:
        {
            // Preset: requires a loaded WeatherPreset (not done here; the command handler loads).
            // For now return an error; the handler will call QueuePreset directly.
            return SinkResult::Error("preset not yet supported by sink (handler does it directly)");
        }
        default:
            // Other commands (params, queries, export) are not mutations
            return SinkResult::Error("not a mutation command");
    }
}

SinkResult DirectSink::Apply(const WeatherCommand& cmd)
{
    using Draoi::HexWorld::Weather::WeatherForcing;

    switch (cmd.kind)
    {
        case WeatherCommandKind::ForceStorm:
        case WeatherCommandKind::ForceHighPressure:
        case WeatherCommandKind::ForceRain:
        case WeatherCommandKind::WindSet:
        {
            // Build forcings and add each one directly
            WeatherForcing forcings[4];
            const uint32_t count = BuildForcingsFromCommand(cmd, forcings, 4);
            for (uint32_t i = 0; i < count; ++i)
            {
                if (!mSim.AddForcing(forcings[i]))
                {
                    return SinkResult::Error("failed to add forcing (too many active or invalid)");
                }
            }
            return SinkResult::Ok("applied immediately");
        }
        case WeatherCommandKind::WindSetRegion:
        {
            // Register a cell set and add one region forcing
            Draoi::HexWorld::Weather::CellSetHandle handle = mSim.RegisterCellSet(cmd.resolvedCells);
            if (handle == Draoi::HexWorld::Weather::kNoCellSet)
            {
                return SinkResult::Error("failed to register cell set (too many sets)");
            }
            WeatherForcing forcing;
            forcing.kind = Draoi::HexWorld::Weather::ForcingKind::WindOverride;
            forcing.cellSet = handle;
            forcing.value = cmd.radians;
            forcing.value2 = cmd.speed;
            forcing.weeksRemaining = 0;   // until cleared
            if (!mSim.AddForcing(forcing))
            {
                return SinkResult::Error("failed to add region forcing");
            }
            return SinkResult::Ok("applied immediately");
        }
        case WeatherCommandKind::WindClear:
        {
            mSim.ClearWindOverrides();
            return SinkResult::Ok("applied immediately");
        }
        case WeatherCommandKind::StateImport:
        {
            // Direct sink does not support state import (needs a full state record decode)
            return SinkResult::Error("state import not supported by direct sink");
        }
        case WeatherCommandKind::LoadPreset:
        {
            // Direct sink does not support preset (needs preset file load and apply logic)
            return SinkResult::Error("preset not supported by direct sink");
        }
        default:
            return SinkResult::Error("not a mutation command");
    }
}

}  // namespace Weather
}  // namespace CoW
