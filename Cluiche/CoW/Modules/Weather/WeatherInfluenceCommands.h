#pragma once
// A4 weather influence commands: the `cow.weather.influence` handler (Feature 7, Task 20) and the thin storm helper behind
// `cow.weather.force` action `storm` (Task 22a). Runs on SimPU.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-influence.md ("Debug and commands", AC 47-51)
//
// Parse once into a typed InfluenceCommand, then call the same stage methods the C++ API uses (WeatherModule's
// AddInfluence/RemoveInfluence/ListInfluences are one-line forwarders to these): no logic is duplicated (AC 51).
// A bad field returns {"success":false,"error":"<field>: <why>","field":"<field>"} and changes nothing.

#include <Shared/Weather/WeatherStage.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Strings/String64.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>

namespace CoW {

enum class InfluenceAction : uint8_t { Add, Remove, List, Clear };

// A fully parsed `cow.weather.influence` request. Only the fields of its `action` are meaningful.
struct InfluenceCommand
{
    InfluenceAction action = InfluenceAction::List;
    // add
    Dia::Core::Containers::String64 kindText;
    Dia::Core::Containers::String64 sourceText;     // "debug" when the request gave none
    float strength = 0.0f;
    uint16_t weeks = 0;
    bool hasFalloff = false;
    Draoi::HexWorld::Weather::InfluenceFalloff falloff = Draoi::HexWorld::Weather::InfluenceFalloff::Smooth;
    bool isCircle = true;
    uint32_t centre = 0;
    uint16_t radius = 0;
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    // remove
    uint32_t id = 0;
    // clear
    bool hasSource = false;                         // clear: only this source (sourceText)
};

struct InfluenceCommandError
{
    Dia::Core::Containers::String64 field;
    Dia::Core::Containers::String256 message;
};

// Parses a request. false: `err` names the field and `cmd` is unusable. Checks types and ranges and that the kind is in
// the catalogue; the book validates the rest (strength, lifetime and region limits) when the command executes.
bool ParseInfluenceCommand(const Json::Value& args, const Draoi::HexWorld::Weather::InfluenceKindCatalogue& catalogue,
                           InfluenceCommand& cmd, InfluenceCommandError& err);

class WeatherInfluenceCommands
{
public:
    // The default `source` name for a debug request, and the one `force storm` uses.
    static constexpr const char* kDefaultSource = "debug";
    static constexpr const char* kStormSource = "debug.force";
    static constexpr const char* kStormKind = "storm";
    static constexpr uint32_t kDefaultStormRadius = 3;
    static constexpr uint32_t kDefaultStormWeeks = 4;   // `force storm` without `weeks`

    explicit WeatherInfluenceCommands(Weather::WeatherStage& stage) : mStage(stage) {}

    // What the registered `cow.weather.influence` name calls.
    Json::Value Handle(const Json::Value& args);

    // `force storm`: kind "storm", source "debug.force", centre `cell`, strength = intensity x max_strength (intensity in
    // (0, 1]), one AddInfluence call. A rejection replies with an error naming the reason. Cell range is the caller's check.
    Json::Value AddStorm(uint32_t cell, float intensity, uint32_t weeks, uint32_t radius);

private:
    Json::Value Add(const InfluenceCommand& cmd);
    Json::Value Remove(const InfluenceCommand& cmd);
    Json::Value List() const;
    Json::Value Clear(const InfluenceCommand& cmd);
    Json::Value AddReply(const Draoi::HexWorld::Weather::InfluenceResult& result, const char* kind, const char* source) const;

    Weather::WeatherStage& mStage;
};

} // namespace CoW
