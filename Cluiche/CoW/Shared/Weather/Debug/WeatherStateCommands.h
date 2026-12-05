// A4 weather debug (Feature 5, task 18): the logic behind `cow.weather.state` export / import as plain functions. The
// command registration that wraps them is task 15. SimPU only (they read the committed sim and queue on the stage).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("cow.weather.state", AC 16)
#pragma once

#include <Shared/Weather/WeatherStage.h>
#include <Shared/WorldStep/WorldSimSaveCodec.h>

#include <string>

namespace CoW {
namespace Weather {

// Where state files live, relative to the working directory (the repo root); same convention as the other CoW exports.
constexpr const char* kDefaultStateDirectory = "Cluiche/out/CoW/weather_states";

struct WeatherStateResult
{
    bool        ok = false;
    std::string message;   // the reply text on success, the rejection reason (and file) otherwise
    std::string path;      // the file written (export) or read (import)
};

// False for an empty name, a path separator ('/' or '\'), a drive colon, ".." or a control character (defence in depth:
// the command parser rejects these too).
bool IsValidStateFileName(const std::string& file);

// Writes the committed state as a `cow.weather_state` envelope to <directory>/<file>.json (the directory is created;
// an existing file is overwritten). Fails with ok false for a bad name, no committed sim, no registry or an IO error.
WeatherStateResult ExportWeatherState(const WeatherStage& stage, const std::string& directory, const std::string& file);

// Reads <directory>/<file>.json and validates it fully (parse, envelope, record against `spec`, dimensions equal to the
// live terrain's) before queueing a StateReplace on the stage. Nothing is queued on any failure, including a full queue.
WeatherStateResult ImportWeatherState(WeatherStage& stage, const WorldStep::RecordSpec& spec,
                                      const std::string& directory, const std::string& file);

} // namespace Weather
} // namespace CoW
