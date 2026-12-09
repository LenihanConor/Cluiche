#pragma once
// A4 weather influence codec: serialization for influence state save/load.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-influence.md (Feature 5, "Save and load")
//
// JSON shape: {"next_id":N,"items":[{id, source, source_entity, kind, added_day, region, strength, lifetime_weeks,
// weeks_applied, in_flight}]}. `kind` is the catalogue id string (not an ordinal); `source` is the system CRC.
// `region` is {"mode":"circle","centre":c,"radius":r,"falloff":f} or {"mode":"cells","cells":[sorted unique]}.
// `falloff` is the number 0 (None), 1 (Linear) or 2 (Smooth). landedDay is not saved.

#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>

#include <DiaCore/Strings/String64.h>
#include <DiaCore/Strings/String256.h>

#include <DiaCore/Json/external/json/json.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

// Which key failed (e.g. "items[2].region.centre") and why.
struct InfluenceCodecError
{
    Dia::Core::Containers::String64  key;
    Dia::Core::Containers::String256 reason;
    Dia::Core::Containers::String256 Message() const;
};

// Writes the book into `out`. The kind id text comes from the book's StringCRC (which keeps its text); a kind with no
// text cannot be written by id, so the call returns false and leaves `out` untouched.
bool EncodeInfluences(const InfluenceBook& book, Json::Value& out);

// All-or-nothing: on false `out` is unchanged and `err` names the key. No book is involved.
bool DecodeInfluences(const Json::Value& json, uint32_t cellCount, const InfluenceRules& rules,
                      const InfluenceKindCatalogue& catalogue, InfluenceBookState& out, InfluenceCodecError& err);

// Consistency check only: a decode into a scratch state that is then dropped.
bool ValidateInfluences(const Json::Value& json, uint32_t cellCount, const InfluenceRules& rules,
                        const InfluenceKindCatalogue& catalogue, InfluenceCodecError& err);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
