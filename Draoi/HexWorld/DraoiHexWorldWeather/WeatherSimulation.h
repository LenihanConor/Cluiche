// A4 weather simulation: owned state, Initialise and seeding, and the weekly Capture / Run / Commit lifecycle.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-data.md (Feature 1),
//       docs/specs/applications/cow/systems/draoihexworldweather/ca-pipeline.md (Feature 2)
#pragma once

#include <DiaParallelExecutor/IParallelExecutor.h>
#include <DraoiHexWorldWeather/SeasonBlend.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/WeatherForcing.h>
#include <DraoiHexWorldWeather/WeatherParameters.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DraoiHexWorldWeather/WeatherStepProfile.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>
#include <DraoiHexWorldWeather/WindDirection.h>

namespace Draoi {
namespace HexWorld {

class BiomeRegistry;

namespace Weather {

// clamp(baseline * (1 - latitudeCoolingFactor * latitude) - lapseRate * elevation, 0, 1). Shared by seeding and Feature 2's solar pass, so
// week-0 temperature and the converged solar target cannot disagree.
float SeasonalTargetTemperature(float baseline, float latitude, float latitudeCoolingFactor, float elevation, float lapseRate);

// The per-cell baseline temperature Initialise / Capture resolve for `season`: `baseline` when given with one entry per
// cell, else the season's table row by biome (registry fallback for unknown biomes, 0.5 for kNoBiome). `out` is replaced.
void ResolveSeasonBaseline(Season season, const WeatherTerrain& terrain, const WeatherParameters& params,
                           const BiomeRegistry& registry, const SeasonalBaselineInput* baseline,
                           Dia::Core::Containers::DynamicArray<float>& out);

// Living Weather: the baseline one Capture latches. Writes `terrain.biome.Size()` floats into `out` (no allocation).
// Per-cell input (when it has one entry per cell): `baseline->temperature`, lerped towards `baseline->temperatureNext` by
// `blend.t` when that is present too. Otherwise the table rows of `blend.a` and `blend.b` by biome, lerped by `blend.t`.
// `blend.t == 0` returns season `a` exactly.
void ResolveBlendedBaseline(const SeasonBlend& blend, const WeatherTerrain& terrain, const WeatherParameters& params,
                            const BiomeRegistry& registry, const SeasonalBaselineInput* baseline, float* out);

class WeatherSimulation
{
public:
    // Validates, then builds the new state aside and swaps it in, so a failed call leaves the previous state unchanged.
    // Returns false (nothing changes) when the terrain is inconsistent or empty, has no water-source cell (EC-01), or
    // `baseline` is given with a length other than the cell count. The caller's terrain is copied, not retained.
    // Seeds spring: temperature from the baseline (the optional per-cell input, else params.seasonalBaseline by biome;
    // an unknown or out-of-range biome takes the registry's fallback biome value, kNoBiome takes 0.5) times the
    // latitude modifier; moisture by water source; pressure 0.5; every other field 0. Reads no S-1 climate layer.
    // Also builds the grid tables and resets forcings, cell sets and the week counter.
    bool Initialise(const WeatherTerrain& terrain, const WeatherParameters& params, const BiomeRegistry& registry,
                    const SeasonalBaselineInput* baseline = nullptr);

    // Re-seeds the committed fields for `season` exactly as Initialise seeds them (same SeedFields, owned terrain), clears
    // the working set, resets the committed week to 0 and the totals and handoff to fresh. Forcings and cell sets are
    // kept (see ClearForcings). False, nothing changes, before Initialise or when `baseline` is not one entry per cell.
    // No allocation. Call only when no step is in flight (between Commit and the next Capture).
    bool Reseed(Season season, const WeatherParameters& params, const BiomeRegistry& registry,
                const SeasonalBaselineInput* baseline = nullptr);
    // Removes every forcing of every kind; cell sets stay. No allocation. Call only when no step is in flight.
    void ClearForcings();

    bool                  IsInitialised() const { return mInitialised; }
    // True from Capture (or RestoreCompleted) until the next Commit or Initialise: a step is in flight.
    bool                  StepInFlight() const { return mStepInFlight; }
    // The committed fields (what the rest of the game reads). Unchanged between Capture and Commit.
    const WeatherFields&  Fields() const { return mBuffers[mCommittedIndex]; }
    // The committed fields of the commit before the last one (what smoothing blends from). Same field set as Fields().
    // Equals Fields() at Initialise, after the first Commit since Initialise / Reseed / RestoreCommitted, and after
    // RestoreCommitted. Unchanged until the next Commit.
    const WeatherFields&  GetPreviousSnapshot() const { return mBuffers[mPreviousIndex]; }
    // The commitDay passed to the last Commit (0 before any). Not saved.
    uint64_t              GetCommittedDay() const { return mCommittedDay; }
    // Write access to the committed fields, for preset fills only. Call only when no step is in flight.
    WeatherFields&        CommittedFieldsForWrite() { return mBuffers[mCommittedIndex]; }
    const WeatherTerrain& Terrain() const { return mTerrain; }

    // ---- Lifecycle (ca-pipeline.md "Lifecycle") -------------------------------------------------------------------
    // Westerly band and per-cell orographic factor used from the next Capture on. The factor array must have one entry
    // per cell (false, nothing changes, otherwise, or before Initialise).
    void SetWesterlyBand(const WesterlyBand& band) { mPendingBand = band; }
    bool SetOrographicFactor(const Dia::Core::Containers::DynamicArray<float>& factor);

    // Copies committed -> working and latches every input Run reads. No allocation. `baseline` with a length other than
    // the cell count is ignored (the table row is used). `hydro.present` with any array not N long is treated as not
    // present; when not present the latched defaults are: surfaceWetness 0, openWater 1 on water-source cells else 0,
    // glacierEligible 0. Does nothing before a successful Initialise.
    void Capture(const WeatherParameters& params, Season season, uint32_t weekOfYear, const BiomeRegistry& registry,
                 const SeasonalBaselineInput* baseline, const HydrologyInputs& hydro, const InfluenceSnapshot& influences);
    // Feature 8. Call after Capture and before Run. Evaluates the set climate (SetClimate) at `evalDay` into the latched
    // climate offsets. No climate, a cell-count mismatch, or no enabled cycle = nothing is written and the neutral
    // values Capture reset stay. Run reads only the latched arrays, never the ClimateCycles object. No allocation.
    void LatchClimate(uint64_t evalDay);
    // Reads only latched state; writes only the working set, handoff, totals and profile. Never allocates.
    void Run(Dia::ParallelExecutor::IParallelExecutor& executor);
    // Rotates previous <- committed <- working <- old previous by index (no field copy; the first Commit since
    // Initialise / Reseed / RestoreCommitted then copies the new committed into previous so the two are equal), records
    // `commitDay`, ++week, decrements forcing timers and drops the expired ones. Also copies the latched
    // climate temperature offset into the committed copy (GetCommittedClimateTemperatureOffset).
    void Commit(uint64_t commitDay);
    // Capture, LatchClimate(climateEvalDay), Run, Commit(climateEvalDay).
    void Step(const WeatherParameters& params, Season season, uint32_t weekOfYear, const BiomeRegistry& registry,
              const SeasonalBaselineInput* baseline, const HydrologyInputs& hydro, const InfluenceSnapshot& influences,
              Dia::ParallelExecutor::IParallelExecutor& executor, uint64_t climateEvalDay = 0);

    // The climate cycles LatchClimate evaluates; null (the default) = no cycles. Non-owning: the object must outlive
    // its use here. A cell count different from the simulation's is ignored (one warning per call). Call only when no
    // step is in flight.
    void SetClimate(const ClimateCycles* climate);
    // The temperature offset latched for the last committed week (all zero with no cycle or before any step). Sized
    // once at Initialise.
    const Dia::Core::Containers::DynamicArray<float>& GetCommittedClimateTemperatureOffset() const { return mCommittedClimateTemp; }

    // False when kMaxForcings are active, the cell (or cell-set handle) is out of range, or a non-wind kind has
    // weeksRemaining 0. WindOverride with weeksRemaining 0 lasts until cleared.
    bool     AddForcing(const WeatherForcing& forcing);
    uint32_t ForcingCount() const { return mForcings.Size(); }
    // Removes every WindOverride forcing (including the until-cleared ones); every other kind stays, in order. No
    // allocation. Call only when no step is in flight (between Commit and the next Capture).
    void     ClearWindOverrides();

    // Sets one cell's biome in the simulation's owned terrain copy; the next Capture's baseline resolution sees it.
    // False, nothing changed, before Initialise or when the cell is out of range. No allocation. Call only when no
    // step is in flight (between Commit and the next Capture).
    bool     SetCellBiome(uint32_t cell, BiomeIndex biome);

    // Registers a region (ascending, de-duplicated, every index < cell count). Returns the handle (its index), or
    // kNoCellSet for an empty, unsorted, duplicated or out-of-range list, a full store (kMaxCellSets) or before Initialise.
    CellSetHandle RegisterCellSet(const Dia::Core::Containers::DynamicArray<uint32_t>& sortedCells);
    // Removes every cell set AND every forcing that references one; per-cell forcings stay.
    void          ClearCellSets();
    uint32_t      CellSetCount() const { return mCellSets.used; }

    // Weather-save restore (weather-save.md). Both validate that the sim is initialised and that every one of the ten
    // arrays (and the biome array) has exactly one entry per cell; on mismatch they return false with no state change.
    // No allocation: the buffers exist from Initialise. Call only when no step is in flight.
    // RestoreCommitted sets the committed week, the committed fields and every cell's biome in the owned terrain.
    bool RestoreCommitted(uint64_t week, const WeatherFields& fields,
                          const Dia::Core::Containers::DynamicArray<BiomeIndex>& biomes);
    // Puts the sim in the "Run finished" state: `fields` becomes the working set, so the next Commit swaps it in.
    bool RestoreCompleted(const WeatherFields& fields);

    uint64_t GetCommittedWeek() const { return mCommittedWeek; }
    void     SetCommittedWeek(uint64_t week) { mCommittedWeek = week; }

    const WeatherHandoff&     GetHandoff() const { return mHandoff; }
    // Valid from Capture to Commit; the buffers are allocated once at Initialise.
    const WeatherFields&      GetWorkingFields() const { return mBuffers[mWorkingIndex]; }
    // Totals of the last committed step (latched by Commit); the working totals are valid from Run to Commit.
    const WeatherGridTotals&  GetGridTotals() const { return mCommittedTotals; }
    const WeatherGridTotals&  GetWorkingTotals() const { return mTotals; }
    const WeatherStepProfile& GetLastProfile() const { return mProfile; }
    const GridTables&         Tables() const { return mTables; }
    const Dia::Core::Containers::DynamicArray<uint32_t>& Neighbours() const { return mTables.neighbours; }
    const CapturedInputs&     Captured() const { return mCaptured; }
    // Read-only views of the live (pre-Capture) stores, so tests can prove Run never reallocates them.
    const Dia::Core::Containers::DynamicArray<WeatherForcing>& LiveForcings() const { return mForcings; }
    const CellSetStore&       LiveCellSets() const { return mCellSets; }
    const Dia::Core::Containers::DynamicArray<float>& PendingOrographic() const { return mPendingOrographic; }

private:
    static void SeedFields(Season season, const WeatherTerrain& terrain, const WeatherParameters& params,
                           const BiomeRegistry& registry, const SeasonalBaselineInput* baseline, WeatherFields& out);

    // Sizes every table, scratch array, working set and latched-input store once. Called last in Initialise.
    void BuildGridTables();

    WeatherTerrain mTerrain;
    WeatherFields  mBuffers[3];          // three roles by index; Commit rotates the indices, never the data
    uint32_t       mCommittedIndex = 0;
    uint32_t       mWorkingIndex = 1;
    uint32_t       mPreviousIndex = 2;
    bool           mPreviousPending = true;   // true until the first Commit after Initialise / Reseed / RestoreCommitted
    uint64_t       mCommittedDay = 0;
    WeatherHandoff mHandoff;
    uint64_t       mCommittedWeek = 0;
    bool           mInitialised = false;
    bool           mStepInFlight = false;

    GridTables     mTables;
    CapturedInputs mCaptured;
    Dia::Core::Containers::DynamicArray<WeatherForcing> mForcings;   // live list, capacity kMaxForcings
    CellSetStore   mCellSets;
    const ClimateCycles* mClimate = nullptr;   // non-owning
    Dia::Core::Containers::DynamicArray<float> mCommittedClimateTemp;
    WesterlyBand   mPendingBand;
    Dia::Core::Containers::DynamicArray<float> mPendingOrographic;
    WeatherGridTotals  mTotals;            // working, written by Run
    WeatherGridTotals  mCommittedTotals;   // latched from mTotals by Commit
    WeatherStepProfile mProfile;
};

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
