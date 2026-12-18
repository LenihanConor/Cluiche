#pragma once
// WeatherTestbedCardSection: the WeatherTestbed card's own section (Feature 1, plan row 18). UI-facing only:
//   - state JSON is the published WeatherTestbedCardStats (bundle id, size, hash, revision, step mode, baseline note, weather
//     health with its Failing cause) read through a stats source; the section never touches module state;
//   - the three stage-owned controls translate to exactly the commands WeatherTestbedCardModel lists and post them through
//     the command sink seam (AC 23: no direct module call). Bundle fields are read-only (PD-015).
// Includes only the stats/command model and the sink seam, never a module header (checked by a test).
// Commands (OnCommand): `set_mode {mode: sync|deferred}`, `step_one_week`, `set_boundary {edge_inflow: bool}`.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (card, AC 23, 24).
#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/ISection.h>
#include <Testbeds/WeatherTestbed/WeatherTestbedCardModel.h>
#include <Testbeds/WeatherTestbed/IWeatherTestbedCommandSink.h>

#include <functional>

namespace CoW {

class WeatherTestbedCardSection : public Dia::VisualDebugger::ISection
{
public:
    static constexpr const char* kId = "weathertestbed";

    using StatsSource = std::function<WeatherTestbedCardStats()>;
    // Empty `stats` renders an unavailable section; an empty `post` makes every control a logged no-op.
    using Poster = std::function<bool(const WeatherTestbedCardCommand&, std::string* outError)>;

    WeatherTestbedCardSection(StatsSource stats, Poster post);

    Dia::Core::StringCRC GetId() const override { return Dia::Core::StringCRC(kId); }
    const char* GetDisplayName() const override { return "WeatherTestbed"; }
    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;

private:
    bool PostAll(const std::vector<WeatherTestbedCardCommand>& commands);

    StatsSource mStats;
    Poster mPost;
};

} // namespace CoW

#endif // DIA_DEBUG
