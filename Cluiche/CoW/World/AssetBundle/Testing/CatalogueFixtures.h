#pragma once

#include <string>

namespace CoW::Testing {

// Small helpers returning catalogue JSON text fixtures.

// Empty catalogue (no assets)
inline std::string EmptyCatalogueFixture()
{
    return R"({
    "assets": []
})";
}

// Catalogue with one game record
inline std::string OneGameRecordFixture()
{
    return R"({
    "assets": [
        {
            "author": "game",
            "content_hash": 0,
            "id": "draoi.weather_params_smoke",
            "references": [],
            "scope": "global",
            "source_path": "Global/Packs/smoke.weather.json",
            "stage_name": "",
            "status": "active",
            "tags": ["world"],
            "type": "draoi.weather_params"
        }
    ]
})";
}

// Catalogue with one hand-authored record (no author field)
inline std::string OneHandAuthoredRecordFixture()
{
    return R"({
    "assets": [
        {
            "content_hash": 0,
            "id": "draoi.weather_params_legacy",
            "references": [],
            "scope": "global",
            "source_path": "Global/Packs/legacy.weather.json",
            "stage_name": "",
            "status": "active",
            "tags": ["world"],
            "type": "draoi.weather_params"
        }
    ]
})";
}

} // namespace CoW::Testing
