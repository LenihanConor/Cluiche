#include <World/Hydrology/Debug/HydrologyFlowArrowsHexOverlay.h>

#ifdef DIA_DEBUG

#include <World/Hydrology/SinkTable.h>

#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>

namespace CoW::Hydrology {

namespace {
// The ramp name in hydrology_view.json (sequential.blue) is informational: two fixed stops (pale blue -> dark blue),
// linearly interpolated per channel.
constexpr float kLowRGB[3]  = { 170.0f, 210.0f, 250.0f };
constexpr float kHighRGB[3] = {  10.0f,  40.0f, 140.0f };
constexpr uint8_t kAlpha = 230;
constexpr float kMinLengthFraction = 0.4f;   // of the cell size, at magnitude 0
constexpr float kMaxLengthFraction = 1.2f;   // at magnitude 1
constexpr float kHeadFraction = 0.3f;        // head line length as a fraction of the shaft
constexpr float kHeadSpread = 0.5f;          // head line sideways offset as a fraction of its length

float Clamp01(float v) { return v != v ? 0.0f : (v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v)); }
uint8_t Lerp(float a, float b, float t) { return static_cast<uint8_t>(a + (b - a) * t + 0.5f); }
}

Dia::Core::RGBA FlowArrowRamp(float magnitude)
{
    const float t = Clamp01(magnitude);
    return Dia::Core::RGBA(Lerp(kLowRGB[0], kHighRGB[0], t), Lerp(kLowRGB[1], kHighRGB[1], t),
                           Lerp(kLowRGB[2], kHighRGB[2], t), kAlpha);
}

float FlowArrowLength(float cellSize, float magnitude)
{
    return cellSize * (kMinLengthFraction + (kMaxLengthFraction - kMinLengthFraction) * Clamp01(magnitude));
}

Dia::Maths::Vector2D FlowArrowTip(const Dia::Maths::Vector2D& centre, uint32_t direction, float length)
{
    const Dia::Maths::Vector2D v = Dia::Geometry2D::HexTopology::DirectionVector(direction % Dia::Geometry2D::kHexDirections);
    return Dia::Maths::Vector2D(centre.x + v.x * length, centre.y + v.y * length);
}

bool HydrologyFlowArrowsHexOverlay::Available() const
{
    if (mGrid == nullptr || mGrid->centresXY == nullptr || mSim == nullptr || !mSim->IsInitialised())
    {
        return false;
    }
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    const Draoi::HexWorld::Hydrology::HydrologyTerrain& t = mSim->Terrain();
    return cells != 0 && mSource.CellCount() == cells &&
           static_cast<uint32_t>(t.width) * static_cast<uint32_t>(t.height) == cells;
}

void HydrologyFlowArrowsHexOverlay::Draw(Dia::Core::IDebugDraw& draw, const Draoi::HexWorld::OverlaySelection&)
{
    if (!Available()) { return; }
    // Per-frame work: up to max_primitives arrows of three line requests each.
    DIA_PROFILE_SCOPE("HydrologyFlowArrowsHexOverlay::Draw", Dia::Observation::Profile::Category::kNone);
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    mPlan.Update(mSource.Version(), *mSim);
    if (mPlan.TakeTruncationWarning())
    {
        DIA_LOG_WARNING(kLogChannel,
                        "HYD: flow arrows overlay truncated to max_primitives=%u (coarse stride %u, %u drawn); logged once per world",
                        static_cast<unsigned>(mPlan.MaxPrimitives()), static_cast<unsigned>(mPlan.CoarseStride()),
                        static_cast<unsigned>(mPlan.PrimitiveCount()));
    }

    const Dia::Core::Containers::DynamicArray<FlowArrowPrimitive>& prims = mPlan.Plan();
    for (uint32_t i = 0; i < prims.Size(); ++i)
    {
        const FlowArrowPrimitive& p = prims[i];
        if (p.cell >= cells || p.direction >= Dia::Geometry2D::kHexDirections) { continue; }
        const Dia::Maths::Vector2D from(mGrid->centresXY[2 * p.cell], mGrid->centresXY[2 * p.cell + 1]);
        const float length = FlowArrowLength(mGrid->cellSize, p.magnitude);
        const Dia::Maths::Vector2D tip = FlowArrowTip(from, p.direction, length);
        const Dia::Core::RGBA colour = FlowArrowRamp(p.magnitude);
        // Shaft first, then two head lines swept back from the tip.
        const Dia::Maths::Vector2D d = Dia::Geometry2D::HexTopology::DirectionVector(p.direction);
        const float head = kHeadFraction * length;
        const float back = head;
        const float side = head * kHeadSpread;
        const Dia::Maths::Vector2D base(tip.x - d.x * back, tip.y - d.y * back);
        draw.RequestDraw(from, tip, colour);
        draw.RequestDraw(tip, Dia::Maths::Vector2D(base.x - d.y * side, base.y + d.x * side), colour);
        draw.RequestDraw(tip, Dia::Maths::Vector2D(base.x + d.y * side, base.y - d.x * side), colour);
    }
}

} // namespace CoW::Hydrology

#endif // DIA_DEBUG
