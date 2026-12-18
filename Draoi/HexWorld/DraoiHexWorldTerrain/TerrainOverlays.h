// Terrain overlays that need only Draoi data, as IHexWorldOverlay implementations: rivers, selection neighbours, region
// edges and the spec-driven marker overlay. Geometry comes from WorldOverlayGeometry; draw output (colours, label size)
// matches the CoW view host's drawers. They read the grid from the view's SharedWorldHexGrid, so they follow in-place
// grid rebuilds. CoW content overlays (sites, guarantee evidence) stay in the application.
// Spec: docs/specs/features/draoi/extract-hexworld-view.md ("What moves, what stays")
#pragma once

#include <DraoiHexWorld/IHexWorldOverlay.h>
#include <DraoiHexWorld/SharedWorldHexGrid.h>
#include <DraoiHexWorldTerrain/GuaranteeSpec.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <DraoiHexWorldTerrain/WorldOverlayGeometry.h>

#include <cstdint>
#include <functional>
#include <vector>

namespace Draoi {
namespace HexWorld {

inline constexpr const char* kTerrainOverlayRivers      = "rivers";
inline constexpr const char* kTerrainOverlayNeighbours  = "selection.neighbours";
inline constexpr const char* kTerrainOverlayRegionEdges = "regions.edges";
inline constexpr float       kTerrainSiteMarkerScale    = 0.45f;   // marker radius = cell size * scale
inline constexpr float       kTerrainLabelFontSize      = 12.0f;

// Region palette lookup: slot (RegionPaletteSlot value) -> 0xRRGGBBAA. The caller resolves it from the layer schema so
// region edges match the Region colour mode.
using RegionColourFn = std::function<uint32_t(uint32_t slot)>;

// Shared plumbing: the session, the view's grid, and the (revision, grid generation) cache key.
class TerrainOverlayBase : public IHexWorldOverlay
{
public:
    uint32_t RebuildCount() const { return mRebuilds; }

protected:
    TerrainOverlayBase(const WorldGenSession& session, const SharedWorldHexGrid& grid) : mSession(session), mGrid(grid) {}

    const WorldGenSession&   mSession;
    const SharedWorldHexGrid& mGrid;
    uint32_t                 mRebuilds = 0;
};

class TerrainRiversOverlay : public TerrainOverlayBase
{
public:
    TerrainRiversOverlay(const WorldGenSession& session, const SharedWorldHexGrid& grid) : TerrainOverlayBase(session, grid) {}
    const char* Id() const override { return kTerrainOverlayRivers; }
    const char* Label() const override { return "Rivers"; }
    bool        DefaultEnabled() const override { return true; }
    bool        Available() const override { return mSession.Revision() > 0; }
    void        Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection& selection) override;

private:
    std::vector<LineSegment> mSegments;
    uint32_t                 mRevision = 0xFFFFFFFFu;
    uint32_t                 mGridGeneration = 0xFFFFFFFFu;
};

// Available() is always true: availability depends on the selection, which Draw reads (nothing is drawn without one).
class TerrainNeighboursOverlay : public TerrainOverlayBase
{
public:
    TerrainNeighboursOverlay(const WorldGenSession& session, const SharedWorldHexGrid& grid) : TerrainOverlayBase(session, grid) {}
    const char* Id() const override { return kTerrainOverlayNeighbours; }
    const char* Label() const override { return "Neighbours 0-5"; }
    bool        DefaultEnabled() const override { return true; }
    bool        Available() const override { return true; }
    void        Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection& selection) override;

private:
    NeighbourOutline mOutline;
    int              mCell = -1;
    uint32_t         mGridGeneration = 0xFFFFFFFFu;
};

class TerrainRegionEdgesOverlay : public TerrainOverlayBase
{
public:
    TerrainRegionEdgesOverlay(const WorldGenSession& session, const SharedWorldHexGrid& grid, RegionColourFn colour)
        : TerrainOverlayBase(session, grid), mColour(std::move(colour)) {}
    const char* Id() const override { return kTerrainOverlayRegionEdges; }
    const char* Label() const override { return "Region edges"; }
    bool        DefaultEnabled() const override { return false; }
    bool        Available() const override { return mSession.Revision() > 0 && mSession.RegionsFresh(); }
    void        Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection& selection) override;

private:
    RegionColourFn         mColour;
    std::vector<RegionEdge> mEdges;
    uint32_t               mRevision = 0xFFFFFFFFu;
    uint32_t               mGridGeneration = 0xFFFFFFFFu;
};

// The guarantee spec's marker overlay (site kind markers with spacing rings, violating pairs in red). Construct only when
// session.GetGuaranteeSpec().hasMarkerOverlay; the spec is copied, so id and label come from data.
class TerrainMarkerOverlay : public TerrainOverlayBase
{
public:
    TerrainMarkerOverlay(const WorldGenSession& session, const SharedWorldHexGrid& grid, const MarkerOverlaySpec& spec)
        : TerrainOverlayBase(session, grid), mSpec(spec) {}
    const char* Id() const override { return mSpec.overlayId.c_str(); }
    const char* Label() const override { return mSpec.label.c_str(); }
    bool        DefaultEnabled() const override { return false; }
    bool        Available() const override;
    void        Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection& selection) override;

private:
    const ValidationResult* FreshEvidenceNow() const;

    MarkerOverlaySpec      mSpec;
    std::vector<MarkerRing> mMarkers;
    uint32_t               mRevision = 0xFFFFFFFFu;
    uint32_t               mGridGeneration = 0xFFFFFFFFu;
    uint32_t               mEvidenceRevision = 0xFFFFFFFFu;
    uint32_t               mReportRevision = 0xFFFFFFFFu;
};

} // namespace HexWorld
} // namespace Draoi
