#include <World/Weather/Debug/WeatherCellDetails.h>

#include <DiaObservation/Log/DiaLog.h>
#include <Shared/WorldSimNames.h>
#ifdef DIA_DEBUG
#include <DraoiHexWorldView/HexWorldView.h>
#endif

#include <cstdio>

namespace CoW {
namespace WeatherDebug {

namespace {
constexpr float kRadiansToDegrees = 57.2957795f;

const float* DataOf(const Dia::Core::Containers::DynamicArray<float>& a, uint32_t n)
{
    return a.Size() == n && n > 0 ? &a[0u] : nullptr;
}
}

bool StageExplainSource::Inputs(ExplainInputs& out) const
{
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = mStage.CommittedSim();
    if (sim == nullptr) { return false; }
    const uint32_t n = sim->Fields().CellCount();
    if (n == 0) { return false; }
    out.terrain = &sim->Terrain();
    out.committed = &sim->Fields();
    const Dia::Core::Containers::DynamicArray<uint32_t>& nb = sim->Neighbours();
    out.neighbours = nb.Size() == n * 6 ? &nb[0u] : nullptr;
    // The latched baseline: what Capture resolved for the current season (zeros until the first Capture).
    out.seasonBaseline = DataOf(sim->Captured().seasonBaseline, n);
    out.orographicFactor = DataOf(sim->Captured().orographicFactor, n);
    out.band = sim->Captured().westerlyBand;
    out.biomes = mStage.GetRegistry();
    out.cellCount = n;
    return out.neighbours != nullptr && out.seasonBaseline != nullptr;
}

WeatherCellDetails::WeatherCellDetails(const IWeatherExplainSource& source, Draoi::HexWorld::WorldCellFields& cellFields)
    : mSource(source), mCellFields(cellFields)
{
}

WeatherCellDetails::~WeatherCellDetails()
{
    Unregister();
}

bool WeatherCellDetails::Register(Dia::CellLayers::CellLayerRegistry& registry, const Dia::Graphics::CellGridDesc* grid)
{
    if (mViewHosted) { return true; }   // the view hosts the rows; a registry provider would double them
    Unregister();
    mExplainer.reset();
    const Dia::CellLayers::CellDetailRegisterResult r = registry.Details().Register(
        grid, kProviderName, fastdelegate::MakeDelegate(this, &WeatherCellDetails::Build));
    if (r != Dia::CellLayers::CellDetailRegisterResult::Ok)
    {
        DIA_LOG_ERROR(Weather::kLogChannel, "WTH: registering the weather cell detail provider '%s' failed (result %d)",
                      kProviderName, static_cast<int>(r));
        return false;
    }
    mRegistry = &registry;
    mGrid = grid;
    return true;
}

#ifdef DIA_DEBUG
bool WeatherCellDetails::AddTo(Draoi::HexWorld::HexWorldView& view)
{
    const bool wasRegistered = mRegistry != nullptr;
    Dia::CellLayers::CellLayerRegistry* registry = mRegistry;
    const Dia::Graphics::CellGridDesc* grid = mGrid;
    Unregister();
    mExplainer.reset();
    if (!view.AddDetailProvider(kViewProviderName, fastdelegate::MakeDelegate(this, &WeatherCellDetails::Build)))
    {
        if (wasRegistered) { Register(*registry, grid); }   // leave things as they were
        DIA_LOG_ERROR(Weather::kLogChannel, "WTH: handing the weather cell detail provider to the HexWorld view failed");
        return false;
    }
    mViewHosted = true;
    return true;
}

#endif // DIA_DEBUG

void WeatherCellDetails::Unregister()
{
    if (mRegistry != nullptr) { mRegistry->Details().Unregister(mGrid, kProviderName); }
    mRegistry = nullptr;
    mGrid = nullptr;
}

void WeatherCellDetails::Build(uint32_t cell, Dia::CellLayers::CellDetailBuilder& builder)
{
    ExplainInputs in;
    if (!mSource.Inputs(in) || cell >= in.cellCount) { return; }
    if (mSource.StepRunning())
    {
        builder.Row("Weather", "step running; committed values return when it finishes");
        return;
    }
    const uint64_t version = mSource.Version();
    if (mExplainer == nullptr || mExplainerTerrain != in.terrain || mExplainerCells != in.cellCount ||
        mExplainerVersion != version)
    {
        mExplainer = std::make_unique<Weather::CellExplainer>(mCellFields, *in.terrain, *in.committed, in.neighbours,
                                                              in.seasonBaseline, in.band, in.orographicFactor);
        mExplainerTerrain = in.terrain;
        mExplainerCells = in.cellCount;
        mExplainerVersion = version;
    }
    mBiomes = in.biomes;
    const Weather::CellExplanation e = mExplainer->Explain(cell);
    const char* biomeName = nullptr;
    if (mBiomes != nullptr && static_cast<uint32_t>(e.biome) < mBiomes->Count()) { biomeName = mBiomes->Name(e.biome); }
    BuildRows(e, biomeName, builder);
}

void WeatherCellDetails::BuildRows(const Weather::CellExplanation& e, const char* biomeName,
                                   Dia::CellLayers::CellDetailBuilder& b)
{
    using Dia::Core::StringCRC;
    namespace FN = Weather::FieldName;
    auto value = [&b](const char* field, float v) {
        b.RowValue(StringCRC(World::LayerSchemaKey(World::kWeather, field).c_str()), v);
    };
    char buf[96];

    b.Section("Committed");
    value(FN::kMoisture, e.moisture);
    value(FN::kPressure, e.pressure);
    value(FN::kTemperature, e.temperature);
    value(FN::kPrecipitation, e.precipitation);
    value(FN::kSnowPack, e.snowPack);
    value(FN::kCloudCover, e.cloudCover);
    value(FN::kWaterToGround, e.waterToGround);
    value(FN::kWindDirection, e.windDirection);
    value(FN::kWindSpeed, e.windSpeed);
    value(FN::kPressureAnomaly, e.pressureAnomaly);

    b.Section("Derived");
    if (biomeName != nullptr) { b.Row("Biome", biomeName); }
    else
    {
        std::snprintf(buf, sizeof(buf), "#%u", static_cast<unsigned>(e.biome));
        b.Row("Biome", buf);
    }
    std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(e.seasonalBaselineTemp));
    b.Row("Baseline temperature", buf);
    std::snprintf(buf, sizeof(buf), "%.0f deg", static_cast<double>(e.prevailingWindAngle * kRadiansToDegrees));
    b.Row("Prevailing wind", buf);
    std::snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(e.snappedDirectionIndex));
    b.Row("Wind direction index", buf);
    std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(e.pressurePerturbMagnitude));
    b.Row("Pressure perturbation", buf);
    std::snprintf(buf, sizeof(buf), "%+.3f", static_cast<double>(e.upwindElevationDiff));
    b.Row("Upwind elevation diff", buf);
    if (e.orographicLiftApplies) { std::snprintf(buf, sizeof(buf), "yes (gain %.3f)", static_cast<double>(e.orographicGain)); }
    else { std::snprintf(buf, sizeof(buf), "no"); }
    b.Row("Orographic lift", buf);
    if (e.distanceToWater == Weather::kDistanceUnknown) { std::snprintf(buf, sizeof(buf), "none"); }
    else { std::snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(e.distanceToWater)); }
    b.Row("Distance to water", buf);
}

} // namespace WeatherDebug
} // namespace CoW
