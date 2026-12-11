// Spec: docs/specs/features/draoi/extract-hexworld-view.md ("What moves, what stays")
#include <DraoiHexWorldTerrain/TerrainOverlays.h>

#include <DiaCore/CRC/StringCRC.h>

namespace Draoi {
namespace HexWorld {

namespace
{
Dia::Core::RGBA FromRgba8(uint32_t c)
{
    return Dia::Core::RGBA(static_cast<uint8_t>((c >> 24) & 0xFFu), static_cast<uint8_t>((c >> 16) & 0xFFu),
                           static_cast<uint8_t>((c >> 8) & 0xFFu), static_cast<uint8_t>(c & 0xFFu));
}
} // namespace

void TerrainRiversOverlay::Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection&)
{
    if (mSession.Revision() == 0 || !mGrid)
        return;
    if (mRevision != mSession.Revision() || mGridGeneration != mGrid.Generation())
    {
        mSegments       = BuildRiverSegments(mSession.World(), *mGrid);
        mRevision       = mSession.Revision();
        mGridGeneration = mGrid.Generation();
        ++mRebuilds;
    }
    const Dia::Core::RGBA colour(70, 150, 255, 255);
    for (const LineSegment& s : mSegments)
        draw.RequestDraw(s.a, s.b, colour);
}

void TerrainNeighboursOverlay::Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection& selection)
{
    if (!selection.hasSelection || !mGrid || selection.cellIndex >= mGrid->CellCount())
        return;
    const int cell = static_cast<int>(selection.cellIndex);
    if (mCell != cell || mGridGeneration != mGrid.Generation())
    {
        mOutline        = BuildNeighbourOutline(*mGrid, cell);
        mCell           = cell;
        mGridGeneration = mGrid.Generation();
        ++mRebuilds;
    }
    const Dia::Core::RGBA line(255, 220, 0, 255);
    for (const LineSegment& s : mOutline.neighbourOutlines)
        draw.RequestDraw(s.a, s.b, line);
    for (int d = 0; d < 6; ++d)
    {
        if (!mOutline.hasLabel[d])
            continue;
        char label[2] = { static_cast<char>('0' + d), '\0' };
        draw.RequestDrawText(mOutline.labelAnchor[d], label, kTerrainLabelFontSize, Dia::Core::RGBA(255, 255, 255, 255));
    }
}

void TerrainRegionEdgesOverlay::Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection&)
{
    if (mSession.Revision() == 0 || !mGrid)
        return;
    if (mRevision != mSession.Revision() || mGridGeneration != mGrid.Generation())
    {
        mEdges          = BuildColouredRegionEdges(mSession.World(), *mGrid);   // empty while regions are not fresh
        mRevision       = mSession.Revision();
        mGridGeneration = mGrid.Generation();
        ++mRebuilds;
    }
    for (const RegionEdge& e : mEdges)
        draw.RequestDraw(e.seg.a, e.seg.b, FromRgba8(mColour ? mColour(e.colourSlot) : 0x808080FFu));
}

const ValidationResult* TerrainMarkerOverlay::FreshEvidenceNow() const
{
    // A failed run that kept the previous world hides all evidence until a Validate runs after the failure.
    if (mSession.EvidenceHiddenByFailure())
        return nullptr;
    return FreshEvidence(mSession.LastReport(), &mSession.Evidence(), mSession.EvidenceRevision(), mSession.Revision());
}

bool TerrainMarkerOverlay::Available() const
{
    return mSession.Revision() > 0 && mSession.RegionsFresh() &&
           mSession.World().sites.Count(Dia::Core::StringCRC(mSpec.kind.c_str())) > 0;
}

void TerrainMarkerOverlay::Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection&)
{
    if (mSession.Revision() == 0 || !mSession.RegionsFresh() || !mGrid)
        return;
    if (mRevision != mSession.Revision() || mGridGeneration != mGrid.Generation() ||
        mEvidenceRevision != mSession.EvidenceRevision() || mReportRevision != mSession.ReportRevision())
    {
        const ValidationResult* ev = FreshEvidenceNow();
        const GuaranteeResult* spacing = ev ? ev->Find(Dia::Core::StringCRC(mSpec.spacingGuarantee.c_str())) : nullptr;
        float spacingParam = mSpec.fallbackRing;
        if (spacing != nullptr)
            for (const Measurement& m : spacing->measurements)
                if (m.keyCrc == MeasurementKeys::MinimumSpacing().Value())
                    spacingParam = m.value;
        mMarkers = BuildMarkers(mSession.World(), *mGrid, Dia::Core::StringCRC(mSpec.kind.c_str()).Value(), spacingParam, spacing,
                                mGrid->CellSize() * kTerrainSiteMarkerScale);
        mRevision         = mSession.Revision();
        mGridGeneration   = mGrid.Generation();
        mEvidenceRevision = mSession.EvidenceRevision();
        mReportRevision   = mSession.ReportRevision();
        ++mRebuilds;
    }
    const Dia::Core::RGBA ok(255, 205, 60, 255);
    const Dia::Core::RGBA ring(120, 170, 255, 255);
    const Dia::Core::RGBA bad(255, 60, 60, 255);
    for (const MarkerRing& m : mMarkers)
    {
        for (const LineSegment& s : m.marker)
            draw.RequestDraw(s.a, s.b, m.violating ? bad : ok);
        for (const LineSegment& s : m.ring)
            draw.RequestDraw(s.a, s.b, m.violating ? bad : ring);
    }
}

} // namespace HexWorld
} // namespace Draoi
