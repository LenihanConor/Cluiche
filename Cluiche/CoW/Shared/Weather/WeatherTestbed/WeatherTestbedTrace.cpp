// Weather testbed trace (Feature 2): the WeatherCheck guard and the run-data weather view.
#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <DiaObservation/Log/DiaLog.h>

#include <limits>

namespace CoW {
namespace WeatherTestbed {

namespace {

namespace SR = Draoi::HexWorld::SimRunner;

// An IWeatherTrace over any weather-kind trace: forwards the layer reads and answers Terrain/Parameters/Setup from the
// WeatherRunData the adapter supplied. Replaces the old static_cast of the runner's trace.
class RunDataWeatherTrace final : public IWeatherTrace
{
public:
    RunDataWeatherTrace(const SR::IWorldSimTrace& inner, const SR::Weather::WeatherRunData& data)
        : mInner(inner), mData(data)
    {
        // The adapter counts the release in committed sim weeks (spin-up end + hold); the trace holds published weeks only,
        // starting after spin-up, so the checks need the release as a trace week.
        mSetup.stormReleaseWeek = data.setup->stormReleaseWeek > data.setup->spinUpWeeks
            ? data.setup->stormReleaseWeek - data.setup->spinUpWeeks : 0u;
        mSetup.stormSpawnCell = data.setup->stormSpawnCell;
        mSetup.holdWeeks = data.setup->holdWeeks;
    }

    uint32_t WeekCount() const override { return mInner.WeekCount(); }
    bool Has(SR::LayerId layer, uint32_t week) const override { return mInner.Has(layer, week); }
    float Cell(SR::LayerId layer, uint32_t week, uint32_t cell) const override { return mInner.Cell(layer, week, cell); }
    const char* LayerName(SR::LayerId layer) const override { return mInner.LayerName(layer); }
    const SR::IWorldView& World() const override { return mInner.World(); }
    const SR::IRegionMap& Regions() const override { return mInner.Regions(); }
    const Draoi::HexWorld::Weather::WeatherTerrain& Terrain() const override { return *mData.terrain; }
    const Draoi::HexWorld::Weather::WeatherParameters& Parameters() const override { return *mData.params; }
    const WeatherSetupInfo& Setup() const override { return mSetup; }

private:
    const SR::IWorldSimTrace&         mInner;
    SR::Weather::WeatherRunData       mData;
    WeatherSetupInfo                  mSetup;
};

const SR::Weather::WeatherRunData* ReadRunData(const SR::IWorldSimTrace& trace)
{
    const auto* data = static_cast<const SR::Weather::WeatherRunData*>(trace.RunData(WeatherSimKind()));
    if (data == nullptr || data->terrain == nullptr || data->params == nullptr || data->setup == nullptr)
    {
        return nullptr;
    }
    return data;
}

SR::CheckResult Reject(const SR::ICheck& check, SR::CheckState state, const char* detail)
{
    SR::CheckResult r;
    r.id = check.Id();
    r.test = check.Test();
    r.kind = check.Kind();
    r.state = state;
    r.measured = std::numeric_limits<double>::quiet_NaN();
    r.detail.SetText(detail);
    return r;
}

}  // namespace

const void* IWeatherTrace::RunData(Dia::Core::StringCRC simKind) const
{
    if (simKind != WeatherSimKind())
    {
        return nullptr;
    }
    const WeatherSetupInfo& setup = Setup();
    mRunSetup = Draoi::HexWorld::SimRunner::Weather::WeatherSetupInfo();
    mRunSetup.stormReleaseWeek = setup.stormReleaseWeek;
    mRunSetup.stormSpawnCell = setup.stormSpawnCell;
    mRunSetup.holdWeeks = setup.holdWeeks;
    mRunView.terrain = &Terrain();
    mRunView.params = &Parameters();
    mRunView.setup = &mRunSetup;
    return &mRunView;
}

Draoi::HexWorld::SimRunner::CheckResult WeatherCheck::Evaluate(const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const
{
    using namespace Draoi::HexWorld::SimRunner;
    const bool primaryOk = inputs.primary.SimKind() == WeatherSimKind();
    const bool comparisonOk = inputs.comparison == nullptr || inputs.comparison->SimKind() == WeatherSimKind();
    if (!primaryOk || !comparisonOk)
    {
        return Reject(*this, CheckState::InvalidWorld, primaryOk ? "comparison trace is not a weather trace" : "primary trace is not a weather trace");
    }
    const Weather::WeatherRunData* primaryData = ReadRunData(inputs.primary);
    if (primaryData == nullptr)
    {
        DIA_LOG_WARNING("WeatherTestbed", "weather check %s: the primary trace carries no weather run data (adapter supplied none)", Id().AsChar());
        return Reject(*this, CheckState::Pending, "the primary trace carries no weather run data (terrain, parameters, setup); the adapter supplied none");
    }
    const Weather::WeatherRunData* comparisonData = inputs.comparison != nullptr ? ReadRunData(*inputs.comparison) : nullptr;
    if (inputs.comparison != nullptr && comparisonData == nullptr)
    {
        DIA_LOG_WARNING("WeatherTestbed", "weather check %s: the comparison trace carries no weather run data (adapter supplied none)", Id().AsChar());
        return Reject(*this, CheckState::Pending, "the comparison trace carries no weather run data (terrain, parameters, setup); the adapter supplied none");
    }
    const RunDataWeatherTrace primary(inputs.primary, *primaryData);
    if (comparisonData == nullptr)
    {
        return EvaluateWeather(primary, nullptr, inputs);
    }
    const RunDataWeatherTrace comparison(*inputs.comparison, *comparisonData);
    return EvaluateWeather(primary, &comparison, inputs);
}

}  // namespace WeatherTestbed
}  // namespace CoW
