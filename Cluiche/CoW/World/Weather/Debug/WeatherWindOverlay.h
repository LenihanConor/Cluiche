// A4 weather-debug Task 13: the wind overlay. Arrow geometry (pure, all configurations) and the draw callback that
// feeds the WindOverlayPlan to IDebugDraw (DIA_DEBUG only: absent from Release builds at compile time).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md (Feature 5, Wind overlay)
#pragma once

#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaCore/Colour/RGBA.h>
#include <DiaCore/DebugDraw/IDebugDraw.h>
#include <DiaMaths/Vector/Vector2D.h>
#include <DiaValueSchema/RampResolver.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <World/Weather/Debug/WeatherLayerSource.h>
#include <World/Weather/Debug/WindOverlayPlan.h>

#include <cstdint>
#include <memory>

namespace CoW {
namespace WeatherDebug {

// Arrow shape. Length of the shaft = kArrowCellFraction * cellSize * (kArrowMinSpeedScale + (1 - kArrowMinSpeedScale) *
// clamp(speed, 0, 1)): monotone in speed, never zero, at most 0.8 of a cell (cellSize is centre-to-corner). The shaft is
// centred on the cell centre. The head is two lines from the tip, at +-150 degrees from the shaft direction, each
// kArrowHeadFraction of the shaft long.
constexpr float kArrowCellFraction = 0.8f;
constexpr float kArrowMinSpeedScale = 0.4f;
constexpr float kArrowHeadFraction = 0.3f;
constexpr float kArrowHeadAngleRadians = 2.61799388f;   // 150 degrees

struct ArrowSegment
{
    Dia::Maths::Vector2D a;
    Dia::Maths::Vector2D b;
};

struct WindArrowGeometry
{
    ArrowSegment shaft;   // tail -> tip
    ArrowSegment headA;   // tip -> barb
    ArrowSegment headB;   // tip -> barb
};

// `direction` is the on-screen counter-clockwise angle in radians (0 = east, as stored in the committed windDirection).
// The debug-draw world is y-DOWN, so the on-screen direction vector is (cos, -sin): a 90 degree wind points UP (negative y).
WindArrowGeometry BuildWindArrow(const Dia::Maths::Vector2D& centre, float cellSize, float direction, float speed);

#ifdef DIA_DEBUG

// The overlay: owns the sampling plan and the speed-to-colour ramp. SimPU (the registry owner's PU) only.
class WeatherWindOverlay
{
public:
    // The fixed colour used while the wind_speed ramp cannot be resolved.
    static Dia::Core::RGBA FallbackColour() { return Dia::Core::RGBA(200, 200, 200, 255); }

    // `source` must outlive this object.
    explicit WeatherWindOverlay(const IWeatherLayerSource& source);
    ~WeatherWindOverlay();
    WeatherWindOverlay(const WeatherWindOverlay&) = delete;
    WeatherWindOverlay& operator=(const WeatherWindOverlay&) = delete;

    // Registers the overlay (id World::LayerId(kWeather, "wind"), label "Wind") on `registry`. Replaces any previous
    // registration made through this object. Starts a new world: a new plan (built at the first draw) from the grid and the config, and the
    // truncation Warning is armed again. On failure logs one Error (channel WTH) and returns false.
    bool Register(Dia::CellLayers::CellLayerRegistry& registry, const Dia::Graphics::CellGridDesc* grid,
                  const Weather::WindOverlayConfig& config);
    void Unregister();
    // Provides the grid and config without a CellLayerRegistry (the shared Draoi view hosts the overlay through
    // WeatherWindHexOverlay instead). Starts a new world exactly like Register does; Register calls this. `grid` must outlive use.
    void Bind(const Dia::Graphics::CellGridDesc* grid, const Weather::WindOverlayConfig& config);
    // True when the bound grid has cell centres and its cell count matches the source (and is non-zero): Draw can produce arrows.
    bool HasUsableGrid() const;
    bool IsRegistered() const { return mRegistry != nullptr; }

    // The weather debug card's toggle (default on). Disabled: Draw returns before touching the plan or the draw sink.
    // Survives Register/Unregister (a new world keeps the user's choice).
    void SetEnabled(bool enabled) { mEnabled = enabled; }
    bool IsEnabled() const { return mEnabled; }

    // The schema service that holds the wind_speed ramp (borrowed, null detaches). The ramp is resolved at the next draw.
    void SetSchema(const Dia::ValueSchema::ValueSchemaService* schema);

    // The draw callback (CellOverlayDesc::draw). 3 line primitives per plan arrow; nothing when the grid has no cell
    // centres or the committed arrays do not match the grid.
    void Draw(Dia::Core::IDebugDraw& draw, const void* selection);

    // Colour for a wind speed: the wind_speed schema ramp, or FallbackColour() while it cannot be resolved.
    Dia::Core::RGBA ColourFor(float speed);

    const Weather::WindOverlayPlan* Plan() const { return mPlan.get(); }
    bool RampResolved() const { return mRampResolved; }
    uint32_t PlanRecomputes() const { return mRecomputes; }

    // Overlay id as a StringCRC (the registered id).
    static Dia::Core::StringCRC OverlayId();
    // The same id as text (World::LayerId(kWeather, "wind")), valid for the process lifetime.
    static const char* OverlayIdText();

private:
    void TryResolveRamp();

    const IWeatherLayerSource& mSource;
    Dia::CellLayers::CellLayerRegistry* mRegistry = nullptr;
    const Dia::Graphics::CellGridDesc* mGrid = nullptr;
    Weather::WindOverlayConfig mConfig;
    std::unique_ptr<Weather::WindOverlayPlan> mPlan;
    uint64_t mLastVersion = 0;
    bool mPlanFresh = false;       // a plan exists and has computed for mLastVersion
    bool mTruncationLogged = false;
    uint32_t mRecomputes = 0;

    const Dia::ValueSchema::ValueSchemaService* mSchema = nullptr;
    std::unique_ptr<Dia::ValueSchema::RampResolver> mResolver;
    Dia::ValueSchema::ResolvedRamp mRamp;
    bool mRampResolved = false;
    bool mFallbackLogged = false;
    bool mEnabled = true;
};

#endif // DIA_DEBUG

} // namespace WeatherDebug
} // namespace CoW
