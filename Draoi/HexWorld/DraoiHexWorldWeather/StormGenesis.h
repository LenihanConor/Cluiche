// A4 Living Weather: the pure choice of where and when the sim starts its own storms.
// The host calls Evaluate at Capture (SimPU) and adds each result to the influence book as a `storm` (source "weather"), so
// the card, preview, saves, caps and advection all see genesis storms as ordinary influences.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md (section 2)
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherParameters.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace StormGenesis
{
    // The game year the seasonal weight is measured on.
    constexpr uint32_t kDaysPerYear = 364;

    // Appends the storms that start at `stepDay` to `out` (cleared first). Pure and idempotent: the same committed fields,
    // terrain, parameters, step day, world seed and live list always give the same descriptors in the same order. It does
    // not know whether the step day was already processed; the host calls it once per step.
    //
    // Eligible cells: Ocean water source, temperature >= storm.min_temperature, moisture >= storm.min_moisture, at least
    // storm.edge_margin from the map edge, and at least storm.min_spacing hex steps from every live storm and every storm
    // picked in this call. Expected storms this week = lerp(rate_calm, rate_stormy, seasonal weight), weight 1 at
    // storm.peak_day and 0 half a year away; with hemisphere_mode split the cells south of storm.equator_latitude (a fraction
    // of MAP HEIGHT, 0 = north edge) peak half a year later and each hemisphere carries its share of the map's rate. The
    // count is floor(expected + frac) with frac a hash of (seed, stepDay, group); the cells taken are the lowest hash scores
    // (ties broken by cell index). The count of live `storm` influences plus new ones never exceeds storm.max_active.
    void Evaluate(const WeatherFields& committed, const WeatherTerrain& terrain, const WeatherParameters& params,
                  uint64_t stepDay, uint64_t worldSeed,
                  const Dia::Core::Containers::DynamicArray<InfluenceInfo>& live,
                  Dia::Core::Containers::DynamicArray<InfluenceDesc>& out);

    // The seed genesis hashes with: the terrain's world seed, else (0 = none) a stable FNV-1a hash of its size and elevations
    // (never 0), so a world with no recorded seed still gets its own repeatable storms.
    uint64_t SeedFor(const WeatherTerrain& terrain);

    struct StepResult
    {
        uint32_t              added = 0;
        uint32_t              rejected = 0;                                  // Add refused (the book's caps, an unknown kind)
        InfluenceRejectReason firstReject = InfluenceRejectReason::None;
        bool                  skippedAlreadyFired = false;                   // the book already holds this step day's genesis storms
    };

    // The host call, once per Capture on SimPU and before the book is latched: Evaluate over the committed fields, then one
    // InfluenceBook::Add per pick (source "weather", stamped `addedDay`). `stepDay` drives the hash and the season; `addedDay`
    // is what the book stores (the host's capture day), and is also the no-re-fire key: a book that already holds a
    // `weather`-source influence added on `addedDay` (a step re-captured after a discard, or a book restored from a save taken
    // after this step's genesis) adds nothing and is left untouched. Needs no saved field: addedDay is already in the save.
    // A rejected add is counted in the result, never fatal.
    StepResult AddForStep(InfluenceBook& book, const InfluenceKindCatalogue& catalogue, const WeatherFields& committed,
                          const WeatherTerrain& terrain, const WeatherParameters& params, uint64_t stepDay, uint32_t addedDay,
                          bool ready);
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
