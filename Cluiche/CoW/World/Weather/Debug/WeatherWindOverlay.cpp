#include <World/Weather/Debug/WeatherWindOverlay.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaValueSchema/RampSample.h>
#include <Shared/WorldSimNames.h>

#include <algorithm>
#include <cmath>

namespace CoW {
namespace WeatherDebug {

WindArrowGeometry BuildWindArrow(const Dia::Maths::Vector2D& centre, float cellSize, float direction, float speed)
{
    using Dia::Maths::Vector2D;
    const float s = speed < 0.0f ? 0.0f : (speed > 1.0f ? 1.0f : speed);
    const float length = kArrowCellFraction * cellSize * (kArrowMinSpeedScale + (1.0f - kArrowMinSpeedScale) * s);
    // y-down world: counter-clockwise on screen means the y component is negated.
    const float dx = std::cos(direction);
    const float dy = -std::sin(direction);
    const float half = 0.5f * length;
    const Vector2D tail(centre.x - dx * half, centre.y - dy * half);
    const Vector2D tip(centre.x + dx * half, centre.y + dy * half);

    const float headLength = kArrowHeadFraction * length;
    const float c = std::cos(kArrowHeadAngleRadians);
    const float sn = std::sin(kArrowHeadAngleRadians);
    // Rotating (dx, dy) by +-150 degrees gives the two barbs, symmetric about the shaft axis.
    const Vector2D barbA(tip.x + headLength * (dx * c - dy * sn), tip.y + headLength * (dx * sn + dy * c));
    const Vector2D barbB(tip.x + headLength * (dx * c + dy * sn), tip.y + headLength * (-dx * sn + dy * c));

    WindArrowGeometry g;
    g.shaft.a = tail;
    g.shaft.b = tip;
    g.headA.a = tip;
    g.headA.b = barbA;
    g.headB.a = tip;
    g.headB.b = barbB;
    return g;
}

#ifdef DIA_DEBUG

namespace {
constexpr const char* kOverlayName = "wind";
constexpr const char* kOverlayLabel = "Wind";
constexpr const char* kOverlayGroup = "Weather";
constexpr const char* kSpeedField = "wind_speed";
}

WeatherWindOverlay::WeatherWindOverlay(const IWeatherLayerSource& source) : mSource(source) {}

WeatherWindOverlay::~WeatherWindOverlay()
{
    Unregister();
}

const char* WeatherWindOverlay::OverlayIdText()
{
    static const World::Name sId = World::LayerId(World::kWeather, kOverlayName);
    return sId.c_str();
}

Dia::Core::StringCRC WeatherWindOverlay::OverlayId()
{
    return Dia::Core::StringCRC(OverlayIdText());
}

bool WeatherWindOverlay::Register(Dia::CellLayers::CellLayerRegistry& registry, const Dia::Graphics::CellGridDesc* grid,
                                  const Weather::WindOverlayConfig& config)
{
    Unregister();
    Bind(grid, config);

    Dia::CellLayers::CellOverlayDesc d;
    d.id = OverlayId();
    d.group.Append(kOverlayGroup);
    d.label.Append(kOverlayLabel);
    d.draw = fastdelegate::MakeDelegate(this, &WeatherWindOverlay::Draw);
    const Dia::CellLayers::CellRegisterResult r = registry.RegisterOverlay(d);
    if (r != Dia::CellLayers::CellRegisterResult::Ok)
    {
        DIA_LOG_ERROR(Weather::kLogChannel, "WTH: registering wind overlay '%s' failed (result %d)",
                      World::LayerId(World::kWeather, kOverlayName).c_str(), static_cast<int>(r));
        mGrid = nullptr;
        return false;
    }
    mRegistry = &registry;
    return true;
}

void WeatherWindOverlay::Bind(const Dia::Graphics::CellGridDesc* grid, const Weather::WindOverlayConfig& config)
{
    mGrid = grid;
    mConfig = config;
    mPlan.reset();   // built lazily at the first draw with cells (the grid may not be filled in yet)
    mPlanFresh = false;
    mTruncationLogged = false;
}

bool WeatherWindOverlay::HasUsableGrid() const
{
    if (mGrid == nullptr || mGrid->centresXY == nullptr) { return false; }
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    return cells != 0 && mSource.CellCount() == cells;
}

void WeatherWindOverlay::Unregister()
{
    if (mRegistry != nullptr) { mRegistry->UnregisterOverlay(OverlayId()); }
    mRegistry = nullptr;
}

void WeatherWindOverlay::SetSchema(const Dia::ValueSchema::ValueSchemaService* schema)
{
    if (schema == mSchema) { return; }
    mSchema = schema;
    mResolver.reset();
    mRampResolved = false;
    mFallbackLogged = false;
}

// Resolves the wind_speed ramp once a schema is available. Until then (or when the key is missing) the fixed fallback
// colour is used and one Warning is logged.
void WeatherWindOverlay::TryResolveRamp()
{
    if (mRampResolved) { return; }
    const Dia::ValueSchema::ValueInfo* info = nullptr;
    if (mSchema != nullptr)
    {
        const World::Name key = World::LayerSchemaKey(World::kWeather, kSpeedField);
        info = mSchema->Find(Dia::Core::StringCRC(key.c_str()));
    }
    if (info != nullptr)
    {
        if (mResolver == nullptr) { mResolver = std::make_unique<Dia::ValueSchema::RampResolver>(*mSchema); }
        mRamp = mResolver->ResolveRamp(*info);
        mRampResolved = true;
        return;
    }
    if (!mFallbackLogged)
    {
        mFallbackLogged = true;
        DIA_LOG_WARNING(Weather::kLogChannel,
                        "WTH: wind overlay cannot resolve the '%s' ramp (%s); drawing arrows in a fixed colour",
                        World::LayerSchemaKey(World::kWeather, kSpeedField).c_str(),
                        mSchema == nullptr ? "no schema service" : "key not in the schema");
    }
}

Dia::Core::RGBA WeatherWindOverlay::ColourFor(float speed)
{
    TryResolveRamp();
    if (!mRampResolved) { return FallbackColour(); }
    const uint32_t rgba = Dia::ValueSchema::SampleRamp(mRamp.mRamp, Dia::ValueSchema::RampT(mRamp, speed));
    return Dia::Core::RGBA(static_cast<unsigned char>((rgba >> 24) & 0xFF), static_cast<unsigned char>((rgba >> 16) & 0xFF),
                           static_cast<unsigned char>((rgba >> 8) & 0xFF), 255);
}

void WeatherWindOverlay::Draw(Dia::Core::IDebugDraw& draw, const void*)
{
    if (!mEnabled) { return; }
    if (mGrid == nullptr || mGrid->centresXY == nullptr) { return; }
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    if (cells == 0 || mSource.CellCount() != cells) { return; }
    // Per-frame work: up to kMaxArrows arrows, three line requests each and a ramp sample per arrow.
    DIA_PROFILE_SCOPE("WeatherWindOverlay::Draw", Dia::Observation::Profile::Category::kNone);
    if (mPlan == nullptr) { mPlan = std::make_unique<Weather::WindOverlayPlan>(mGrid->width, mGrid->height, mConfig); }
    const float* direction = mSource.Field(WeatherField::WindDirection);
    const float* speed = mSource.Field(WeatherField::WindSpeed);
    const float* pressure = mSource.Field(WeatherField::Pressure);
    if (direction == nullptr || speed == nullptr || pressure == nullptr) { return; }

    // The plan is rebuilt only when the committed data changed (the source version moves once per commit).
    const uint64_t version = mSource.Version();
    if (!mPlanFresh || version != mLastVersion)
    {
        DIA_TRACE_ZONE("WeatherWindOverlay::PlanUpdate", Dia::Observation::Trace::Category::kNone);
        mPlan->Update(version, direction, speed, pressure);
        mLastVersion = version;
        mPlanFresh = true;
        ++mRecomputes;
        if (mPlan->Truncated() && !mTruncationLogged)
        {
            mTruncationLogged = true;
            DIA_LOG_WARNING(Weather::kLogChannel,
                            "WTH: wind overlay plan truncated to the arrow cap (%u refinement arrows dropped, %u drawn); logged once per world",
                            static_cast<unsigned>(mPlan->DroppedRefinements()), static_cast<unsigned>(mPlan->ArrowCount()));
        }
    }

    const Dia::Core::Containers::DynamicArray<Weather::WindArrow>& arrows = mPlan->Plan();
    for (uint32_t i = 0; i < arrows.Size(); ++i)
    {
        const Weather::WindArrow& a = arrows[i];
        if (a.cell >= cells) { continue; }
        const Dia::Maths::Vector2D centre(mGrid->centresXY[2 * a.cell], mGrid->centresXY[2 * a.cell + 1]);
        const WindArrowGeometry g = BuildWindArrow(centre, mGrid->cellSize, a.direction, a.speed);
        const Dia::Core::RGBA colour = ColourFor(a.speed);
        draw.RequestDraw(g.shaft.a, g.shaft.b, colour);
        draw.RequestDraw(g.headA.a, g.headA.b, colour);
        draw.RequestDraw(g.headB.a, g.headB.b, colour);
    }
}

#endif // DIA_DEBUG

} // namespace WeatherDebug
} // namespace CoW
