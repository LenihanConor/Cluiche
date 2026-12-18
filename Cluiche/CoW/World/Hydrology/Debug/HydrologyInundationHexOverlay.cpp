#include <World/Hydrology/Debug/HydrologyInundationHexOverlay.h>

#ifdef DIA_DEBUG

#include <World/Hydrology/SinkTable.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>

namespace CoW::Hydrology {

namespace {
// The shipped hydrology_view.json has no inundation colour keys (only max_primitives), so these are fixed constants.
const Dia::Core::RGBA kFillColour(40, 120, 220, 110);
const Dia::Core::RGBA kOutlineColour(10, 50, 140, 255);
constexpr float kFillHalfFraction = 0.8f;      // of the centre-to-corner cell size
constexpr float kOutlineHalfFraction = 0.95f;
}

bool HydrologyInundationHexOverlay::Available() const
{
    if (mGrid == nullptr || mGrid->centresXY == nullptr || mOpenWater == nullptr) { return false; }
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    return cells != 0 && mSource.CellCount() == cells && mOpenWaterCount == cells;
}

void HydrologyInundationHexOverlay::Draw(Dia::Core::IDebugDraw& draw, const Draoi::HexWorld::OverlaySelection&)
{
    if (!Available()) { return; }
    // Per-frame work: up to max_primitives rect requests.
    DIA_PROFILE_SCOPE("HydrologyInundationHexOverlay::Draw", Dia::Observation::Profile::Category::kNone);
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    mPlan.Update(mSource.Version(), mOpenWater);
    if (mPlan.TakeTruncationWarning())
    {
        DIA_LOG_WARNING(kLogChannel,
                        "HYD: inundation overlay truncated to max_primitives=%u (coarse stride %u, %u drawn); logged once per world",
                        static_cast<unsigned>(mPlan.MaxPrimitives()), static_cast<unsigned>(mPlan.CoarseStride()),
                        static_cast<unsigned>(mPlan.PrimitiveCount()));
    }

    const Dia::Core::Containers::DynamicArray<InundationPrimitive>& prims = mPlan.Plan();
    for (uint32_t i = 0; i < prims.Size(); ++i)
    {
        const InundationPrimitive& p = prims[i];
        if (p.cell >= cells) { continue; }
        const float cx = mGrid->centresXY[2 * p.cell];
        const float cy = mGrid->centresXY[2 * p.cell + 1];
        if (p.kind == InundationPrimitive::Kind::Fill)
        {
            const float h = kFillHalfFraction * mGrid->cellSize;
            draw.RequestDrawRect(Dia::Maths::Vector2D(cx - h, cy - h), Dia::Maths::Vector2D(cx + h, cy + h),
                                 Dia::Core::RGBA(0, 0, 0, 0), kFillColour);
        }
        else
        {
            const float h = kOutlineHalfFraction * mGrid->cellSize;
            draw.RequestDrawRect(Dia::Maths::Vector2D(cx - h, cy - h), Dia::Maths::Vector2D(cx + h, cy + h), kOutlineColour);
        }
    }
}

} // namespace CoW::Hydrology

#endif // DIA_DEBUG
