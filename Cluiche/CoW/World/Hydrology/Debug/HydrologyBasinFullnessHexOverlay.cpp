#include <World/Hydrology/Debug/HydrologyBasinFullnessHexOverlay.h>

#ifdef DIA_DEBUG

#include <World/Hydrology/SinkTable.h>

#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>

namespace CoW::Hydrology {

namespace {
// The ramp name in hydrology_view.json (sequential.heat) is informational: these three stops are fixed constants
// (pale yellow -> orange -> dark red), linearly interpolated per channel.
struct Stop { float r, g, b; };
constexpr Stop kLow  = { 255.0f, 240.0f, 170.0f };
constexpr Stop kMid  = { 245.0f, 140.0f,  40.0f };
constexpr Stop kHigh = { 150.0f,  20.0f,  20.0f };
constexpr uint8_t kAlpha = 170;
constexpr float kHalfFraction = 0.9f;   // of the centre-to-corner cell size

uint8_t Lerp(float a, float b, float t) { return static_cast<uint8_t>(a + (b - a) * t + 0.5f); }
}

Dia::Core::RGBA BasinFullnessRamp(float fullness)
{
    const float f = fullness != fullness ? 0.0f : (fullness < 0.0f ? 0.0f : (fullness > 1.0f ? 1.0f : fullness));
    const Stop& a = f < 0.5f ? kLow : kMid;
    const Stop& b = f < 0.5f ? kMid : kHigh;
    const float t = f < 0.5f ? f * 2.0f : (f - 0.5f) * 2.0f;
    return Dia::Core::RGBA(Lerp(a.r, b.r, t), Lerp(a.g, b.g, t), Lerp(a.b, b.b, t), kAlpha);
}

bool HydrologyBasinFullnessHexOverlay::Available() const
{
    if (mGrid == nullptr || mGrid->centresXY == nullptr || mSim == nullptr || mParams == nullptr || !mSim->IsInitialised())
    {
        return false;
    }
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    const Draoi::HexWorld::Hydrology::HydrologyTerrain& t = mSim->Terrain();
    return cells != 0 && mSource.CellCount() == cells &&
           static_cast<uint32_t>(t.width) * static_cast<uint32_t>(t.height) == cells;
}

void HydrologyBasinFullnessHexOverlay::Draw(Dia::Core::IDebugDraw& draw, const Draoi::HexWorld::OverlaySelection&)
{
    if (!Available()) { return; }
    // Per-frame work: up to max_primitives rect requests.
    DIA_PROFILE_SCOPE("HydrologyBasinFullnessHexOverlay::Draw", Dia::Observation::Profile::Category::kNone);
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    mPlan.Update(mSource.Version(), *mSim, *mParams);
    if (mPlan.TakeTruncationWarning())
    {
        DIA_LOG_WARNING(kLogChannel,
                        "HYD: basin fullness overlay truncated to max_primitives=%u (coarse stride %u, %u drawn); logged once per world",
                        static_cast<unsigned>(mPlan.MaxPrimitives()), static_cast<unsigned>(mPlan.CoarseStride()),
                        static_cast<unsigned>(mPlan.PrimitiveCount()));
    }

    const Dia::Core::Containers::DynamicArray<BasinFullnessPrimitive>& prims = mPlan.Plan();
    const float h = kHalfFraction * mGrid->cellSize;
    for (uint32_t i = 0; i < prims.Size(); ++i)
    {
        const BasinFullnessPrimitive& p = prims[i];
        if (p.cell >= cells) { continue; }
        const float cx = mGrid->centresXY[2 * p.cell];
        const float cy = mGrid->centresXY[2 * p.cell + 1];
        draw.RequestDrawRect(Dia::Maths::Vector2D(cx - h, cy - h), Dia::Maths::Vector2D(cx + h, cy + h),
                             Dia::Core::RGBA(0, 0, 0, 0), BasinFullnessRamp(p.fullness));
    }
}

} // namespace CoW::Hydrology

#endif // DIA_DEBUG
