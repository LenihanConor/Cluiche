// Inline copies of the four shipped hydrology presets so Draoi tests need no game assets.
// SOURCE OF TRUTH: the shipped <name>.hydro_preset.json files owned by the application. When a shipped file is tuned,
// update the matching constant here. The application-side shipped-preset test parses both and compares them, so
// drift fails that test (nothing else compares them).
#pragma once

#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorldHydrology/HydrologyPreset.h>

#include <string>

namespace Draoi::HexWorld::Hydrology {

inline const char* const kMeltPulseJson = R"JSON({
    "format": "draoi.hydro_preset",
    "version": 1,
    "name": "melt_pulse",
    "startWeek": 0,
    "selectors": {
        "mountains": { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.6 },
        "rivers":    { "op": "==", "slot": "terrain", "field": "is_river", "value": 1 }
    },
    "fills": [
        { "field": "glacier", "value": 0.0, "where": "all" },
        { "field": "soilMoisture", "fraction": 0.2, "where": "all" }
    ],
    "phases": [
        { "weeks": 13,
          "temperature": { "base": 0.1 },
          "snowPack": { "base": 0.0, "where": [ { "selector": "mountains", "value": 0.9 } ] },
          "waterToGround": { "base": 0.02 } },
        { "weeks": 26,
          "temperature": { "base": 0.6 },
          "waterToGround": { "base": 0.03 },
          "melt": { "where": "mountains", "perWeek": 0.15, "weeks": 6 } },
        { "weeks": 13,
          "temperature": { "base": 0.4 },
          "waterToGround": { "base": 0.02 } }
    ]
}
)JSON";

inline const char* const kWetThenDryJson = R"JSON({
    "format": "draoi.hydro_preset",
    "version": 1,
    "name": "wet_then_dry",
    "startWeek": 0,
    "selectors": {
        "dry_basins": { "op": "==", "slot": "hydro", "field": "basin_kind", "value": 2 }
    },
    "fills": [
        { "field": "soilMoisture", "fraction": 0.5, "where": "all" }
    ],
    "basinFill": [ { "where": "dry_basins", "fraction": 0.0 } ],
    "phases": [
        { "weeks": 52, "temperature": { "base": 0.4 }, "waterToGround": { "base": 0.035 } },
        { "weeks": 520, "temperature": { "base": 0.8 }, "waterToGround": { "base": 0.004 } }
    ]
}
)JSON";

inline const char* const kIceAgeJson = R"JSON({
    "format": "draoi.hydro_preset",
    "version": 1,
    "name": "ice_age",
    "startWeek": 0,
    "selectors": {
        "mountains": { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.6 },
        "uplands":   { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.4 }
    },
    "phases": [
        { "weeks": 1040,
          "temperature": { "base": 0.05 },
          "snowPack": { "base": 0.0, "where": [ { "selector": "uplands", "value": 0.8 } ] },
          "waterToGround": { "base": 0.012 },
          "glacierInput": { "base": 0.0, "where": [ { "selector": "mountains", "value": 0.01 } ] } },
        { "weeks": 52, "temperature": { "base": 0.2 }, "waterToGround": { "base": 0.015 } },
        { "weeks": 52, "temperature": { "base": 0.3 }, "waterToGround": { "base": 0.017 } },
        { "weeks": 52, "temperature": { "base": 0.4 }, "waterToGround": { "base": 0.019 } },
        { "weeks": 52, "temperature": { "base": 0.5 }, "waterToGround": { "base": 0.02 } },
        { "weeks": 52, "temperature": { "base": 0.6 }, "waterToGround": { "base": 0.02 } },
        { "weeks": 26,
          "temperature": { "base": 0.7 },
          "waterToGround": { "base": 0.03 },
          "melt": { "where": "mountains", "perWeek": 0.15, "weeks": 6 } }
    ]
}
)JSON";

inline const char* const kFlashFloodFordsJson = R"JSON({
    "format": "draoi.hydro_preset",
    "version": 1,
    "name": "flash_flood_fords",
    "startWeek": 0,
    "derived": {
        "upstream_of_crossing": { "upstream": { "of": "protected", "maxSteps": 40 } }
    },
    "selectors": {
        "protected":          { "op": "==", "slot": "terrain", "field": "is_protected", "value": 1 },
        "upstreamOfCrossing": { "op": "==", "slot": "derived", "field": "upstream_of_crossing", "value": 1 }
    },
    "fills": [
        { "field": "soilMoisture", "fraction": 0.8, "where": "all" }
    ],
    "phases": [
        { "weeks": 8,  "waterToGround": { "base": 0.02 } },
        { "weeks": 2,  "waterToGround": { "base": 0.02, "where": [ { "selector": "upstreamOfCrossing", "value": 0.4 } ] } },
        { "weeks": 12, "waterToGround": { "base": 0.02 } }
    ]
}
)JSON";

// Parses `json` and loads it with the default field vocabulary. On failure returns false with `error` filled.
inline bool LoadTestPreset(const char* json, HydrologyPreset& out, std::string* error = nullptr)
{
    Json::Value doc;
    Json::Reader reader;
    if (!reader.parse(json, doc))
    {
        if (error) *error = "json parse failed";
        return false;
    }
    PresetError err;
    if (!LoadHydrologyPreset(doc, out, err))
    {
        if (error) *error = std::string(err.key.AsCStr()) + ": " + err.reason.AsCStr();
        return false;
    }
    return true;
}

} // namespace Draoi::HexWorld::Hydrology
