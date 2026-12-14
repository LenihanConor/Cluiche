// A4 weather-debug Task 13: the per-cell detail provider for the Selection Inspector. Drives ExplainCell (pure) and turns
// its CellExplanation into rows. Registered with CellLayerRegistry::Details(); gating ("exactly one cell selected") is the
// caller's (ShouldRunProviders). SimPU (the registry owner's PU) only.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md (Feature 5, Per-cell detail rows)
#pragma once

#include <DiaCellLayers/CellLayerRegistry.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>
#include <DraoiHexWorldWeather/WindDirection.h>
#include <World/Weather/Debug/ExplainCell.h>
#include <World/Weather/WeatherStage.h>

#include <cstdint>
#include <memory>

namespace Draoi { namespace HexWorld { class HexWorldView; } }

namespace CoW {
namespace WeatherDebug {

// Borrowed views of what CellExplainer needs; valid until the next Capture / world change (SimPU).
struct ExplainInputs
{
    const Draoi::HexWorld::Weather::WeatherTerrain* terrain = nullptr;
    const Draoi::HexWorld::Weather::WeatherFields*  committed = nullptr;
    const uint32_t*  neighbours = nullptr;        // cellCount * 6, kNoCell past the edge
    const float*     seasonBaseline = nullptr;    // per cell, the baseline the last Capture resolved (the current season's)
    const float*     orographicFactor = nullptr;  // per cell, or null for 1 everywhere
    Draoi::HexWorld::Weather::WesterlyBand band;
    const Draoi::HexWorld::BiomeRegistry* biomes = nullptr;   // biome names; null prints the index
    uint32_t         cellCount = 0;
};

class IWeatherExplainSource
{
public:
    virtual ~IWeatherExplainSource() {}
    // False when there is no readable sim yet (no world ready): the provider then adds no rows.
    virtual bool Inputs(ExplainInputs& out) const = 0;
    // Changes when the committed values change (a commit, a new sim).
    virtual uint64_t Version() const = 0;
    // True while the weekly step runs: committed reads through WorldCellFields are forbidden then.
    virtual bool StepRunning() const = 0;
};

// The production source over WeatherStage. The season baseline is the one the sim latched at its last Capture
// (CapturedInputs::seasonBaseline): the current season's, one entry per cell; all zero before the first Capture.
class StageExplainSource : public IWeatherExplainSource
{
public:
    explicit StageExplainSource(const Weather::WeatherStage& stage) : mStage(stage) {}
    bool Inputs(ExplainInputs& out) const override;
    uint64_t Version() const override { return mStage.CommitCount(); }
    bool StepRunning() const override { return *mStage.StepRunningFlag(); }

private:
    const Weather::WeatherStage& mStage;
};

class WeatherCellDetails
{
public:
    // The provider name (the Section row title the registry emits) and registry key.
    static constexpr const char* kProviderName = "Weather";

    // `source` and `cellFields` (the WorldCellFields slot 'weather' owner) must outlive this object.
    WeatherCellDetails(const IWeatherExplainSource& source, Draoi::HexWorld::WorldCellFields& cellFields);
    ~WeatherCellDetails();
    WeatherCellDetails(const WeatherCellDetails&) = delete;
    WeatherCellDetails& operator=(const WeatherCellDetails&) = delete;

    // Registers the provider on `grid`. Replaces any previous registration made through this object. On failure logs one
    // Error (channel WTH) and returns false.
    // Once AddTo has succeeded the view is the host and Register is a no-op returning true (no second provider on the grid).
    bool Register(Dia::CellLayers::CellLayerRegistry& registry, const Dia::Graphics::CellGridDesc* grid);
    void Unregister();
    bool IsRegistered() const { return mRegistry != nullptr; }

    // Roadmap W1 (AC 30): hands the provider to the shared HexWorldView so the rows show in the HexWorld Viewer's selection
    // block. Retires any CellLayerRegistry registration made through this object (W2 removes that path). The provider is
    // named kViewProviderName: the view already registers a provider named after the offering system ("Weather"), so the
    // two must differ. False (nothing changed) when the view rejects it. This object must outlive the view's Teardown.
    static constexpr const char* kViewProviderName = "Weather detail";
#ifdef DIA_DEBUG
    bool AddTo(Draoi::HexWorld::HexWorldView& view);   // the view is DIA_DEBUG only
#endif
    bool IsViewHosted() const { return mViewHosted; }

    // The provider callback (CellDetailProviderFn). No rows for a cell past the cell count or before a sim is readable;
    // one text row while the step runs.
    void Build(uint32_t cell, Dia::CellLayers::CellDetailBuilder& builder);

    // Pure: the rows for one explanation (about 20; always within CellDetailBuilder::kMaxRowsPerProvider).
    // `biomeName` may be null (the index is printed).
    static void BuildRows(const Weather::CellExplanation& e, const char* biomeName, Dia::CellLayers::CellDetailBuilder& builder);

    // Feature 7-9 rows (influence ids, climate offsets, A5 inputs) are intentionally absent: those features are not built.

private:
    const IWeatherExplainSource& mSource;
    Draoi::HexWorld::WorldCellFields& mCellFields;
    Dia::CellLayers::CellLayerRegistry* mRegistry = nullptr;
    const Dia::Graphics::CellGridDesc* mGrid = nullptr;
    bool mViewHosted = false;

    // The explainer copies the neighbour table once, so it is cached and rebuilt when the sim or the commit changes.
    std::unique_ptr<Weather::CellExplainer> mExplainer;
    const void* mExplainerTerrain = nullptr;
    uint32_t mExplainerCells = 0;
    uint64_t mExplainerVersion = 0;
    const Draoi::HexWorld::BiomeRegistry* mBiomes = nullptr;
};

} // namespace WeatherDebug
} // namespace CoW
