// Roadmap W1 part 2 (plan row 27b, AC 29): the wind overlay hosted by the shared Draoi HexWorldView through
// IHexWorldOverlay. A thin adapter over the existing WeatherWindOverlay (DIA_DEBUG only, like it): the view owns the
// enabled toggle and the draw-drop count (hexworld_view.dropped_lines); this class adds no counting of its own.
#pragma once

#ifdef DIA_DEBUG

#include <DraoiHexWorld/IHexWorldOverlay.h>
#include <World/Weather/Debug/WeatherWindOverlay.h>

namespace CoW {
namespace WeatherDebug {

class WeatherWindHexOverlay : public Draoi::HexWorld::IHexWorldOverlay
{
public:
    // Non-owning; `wind` must outlive this adapter and any view hosting it.
    explicit WeatherWindHexOverlay(WeatherWindOverlay& wind) : mWind(wind) {}

    // The layer id string of WeatherWindOverlay::OverlayId() (World::LayerId(kWeather, "wind")): one source of truth.
    const char* Id() const override;
    const char* Label() const override { return "Wind"; }
    bool DefaultEnabled() const override { return true; }
    // Cells exist, the bound grid matches them, and the card toggle is on. While W1/W2 both paths exist the wrapped
    // overlay's SetEnabled(false) reports "unavailable" here instead of silently drawing nothing; W2 retires the card toggle.
    bool Available() const override { return mWind.IsEnabled() && mWind.HasUsableGrid(); }
    // The selection is unused by wind. Calls WeatherWindOverlay::Draw only; the view decides whether to draw at all.
    void Draw(Dia::Core::IDebugDraw& draw, const Draoi::HexWorld::OverlaySelection&) override { mWind.Draw(draw, nullptr); }

private:
    WeatherWindOverlay& mWind;
};

} // namespace WeatherDebug
} // namespace CoW

#endif // DIA_DEBUG
