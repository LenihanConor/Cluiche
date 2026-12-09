// S-1 World Generation map view: a thin CoW adapter over the shared Draoi HexWorldView (extract-hexworld-view task 7).
// The view owns the grid registration and rebuild, layer registration, uploader, viewer domain, camera, input and the
// Update/Draw plumbing. This host feeds it the terrain package's offer (TerrainFieldOffer) and the terrain view config
// (Global/WorldGen/worldgen_view.json; extra stratum layers are appended to it from the offer), hosts the Draoi terrain
// overlays (rivers, neighbours, region edges, spec marker overlay) plus the CoW-only overlays (sites per kind, guarantee
// evidence), adds the "Terrain" cell-detail provider and implements CoW's IWorldGenView on top (site kinds, guarantee
// extensions). Camera2D/InputStream port binding stays here (PD-012); the registration of Viewer() with the debug-domain
// registry and of DebugLayer() with the layer manager is the caller's.
//
// Per Sim frame the owner calls Update(ctx). The viewer itself is driven by Draw(IDebugDraw&) from the debug layer manager
// (DebugLayer() is the IVisualDebugger to register).
// Spec: docs/specs/features/draoi/extract-hexworld-view.md
#pragma once

#ifdef DIA_DEBUG

#include "World/WorldGen/IWorldGenView.h"

#include <DraoiHexWorldView/HexWorldView.h>
#include <DraoiHexWorldTerrain/TerrainFieldOffer.h>
#include <DraoiHexWorldTerrain/TerrainOverlays.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <DraoiHexWorld/SharedWorldHexGrid.h>
#include <DraoiHexWorld/WorldHexGrid.h>
#include <DraoiHexWorldTerrain/WorldLayerSource.h>
#include <DraoiHexWorldTerrain/WorldOverlayGeometry.h>

#include <DiaCellLayers/CellDetailRegistry.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaCellLayers/CellLayerViewerDomain.h>
#include <DiaCellLayers/MirrorQueries.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/DebugDraw/IDebugDraw.h>
#include <DiaCore/DebugDraw/IVisualDebugger.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <DiaGraphics/CellField/CellFieldRegistry.h>
#include <DiaMaths/Vector/Vector2D.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Cluiche { namespace AppFlow { class Camera2DModule; class InputStreamModule; } }
namespace Dia { namespace ValueSchema { class ValueSchemaService; } }

namespace CoW {

class WorldGenViewHost : public IWorldGenView
{
public:
    // One frame of raw input, already mapped: the viewer's pointer frame plus the camera keys and wheel.
    using InputSnapshot = Draoi::HexWorld::HexWorldView::InputSnapshot;

    struct Deps
    {
        // Required.
        Dia::CellLayers::CellLayerRegistry*         registry = nullptr;   // CellLayersModule's registry (SimPU)
        Dia::Graphics::CellFieldRegistry*           cellField = nullptr;  // "KernelCellFieldRegistry" stream
        // Optional.
        const Dia::ValueSchema::ValueSchemaService* schema = nullptr;     // "ValueSchemaService" stream; null = no schema data
        // The world's shared hex grid (WorldGenerationModule::HexGridOwner()). The host registers against it and
        // drives its rebuilds. Null = the host keeps a private grid (unit tests).
        Draoi::HexWorld::SharedWorldHexGrid*        sharedGrid = nullptr;
        Dia::CellLayers::IMirrorQueryRegistrar*     registrar = nullptr;  // sim-hosted cells.* commands; null = not registered
        // Terrain view config (worldgen_view.json). Empty = the catalogue alias kViewConfigAlias through PathStore.
        std::string                                 viewConfigPath;

        // Application modules (stage module fills these). When a port below is empty and the module is set, the host binds it.
        Cluiche::AppFlow::Camera2DModule*           camera = nullptr;
        Cluiche::AppFlow::InputStreamModule*        input = nullptr;

        // Ports (the unit-test seam, also what the module pointers are bound to).
        std::function<Dia::Maths::Vector2D()>        windowSize;                       // viewport pixels
        std::function<void(float&, float&, float&)>  getCamera;                        // centreX, centreY, zoom
        std::function<void(float, float, float)>     setCamera;                        // centreX, centreY, zoom
        std::function<bool(InputSnapshot&)>          readInput;                        // false = no input this frame
    };

    WorldGenViewHost(Draoi::HexWorld::WorldGenSession& session, const Deps& deps);
    ~WorldGenViewHost() override;
    WorldGenViewHost(const WorldGenViewHost&)            = delete;
    WorldGenViewHost& operator=(const WorldGenViewHost&) = delete;

    // Hosts the overlays, builds the shared view (layers, uploader, viewer, cells.* commands) and adds the Terrain detail provider.
    bool Build();
    // Once per Sim frame: size check, input -> camera -> pointer frame.
    void Update(const Dia::SimTime::SimTimeContext& ctx);
    // Once per draw: drives the viewer. Call from DebugLayer().
    void Draw(Dia::Core::IDebugDraw& draw);
    // Unregisters commands, overlays, layers and details, then destroys the viewer and uploader. Idempotent.
    void Teardown();
    bool IsBuilt() const { return mView && mView->IsBuilt(); }

    // Re-syncs with session.Dimensions(); a no-op when they match the grid. Update and Draw call this themselves.
    void OnSizeChanged();

    // The IVisualDebugger to register with the debug layer manager (its Draw calls WorldGenViewHost::Draw).
    Dia::Debug::IVisualDebugger& DebugLayer() { return mDebugLayer; }

    // Frames in which the viewer uploaded layer data (one per revision on idle sessions; a base switch also counts).
    uint32_t UploadCount() const { return mView ? mView->UploadCount() : 0u; }
    // Session revision whose data the viewer last uploaded; equals session.Revision() once the new world is visible.
    uint32_t LayerVersion() const { return mUploadedRevision; }
    uint64_t ReadFailures() const { return mView ? mView->ReadFailures() : 0u; }
    // Largest IDebugDraw::DroppedCount() seen at the end of a viewer draw (the DebugDraw budget overflow signal).
    uint32_t DroppedCount() const { return mView ? mView->DroppedCount() : 0u; }

    const Draoi::HexWorld::WorldHexGrid& Grid() const { return *mGrid; }
    Dia::CellLayers::CellLayerViewerDomain* Viewer() { return mView ? mView->Viewer() : nullptr; }
    const Draoi::HexWorld::WorldCameraController& Camera() const { return mView ? mView->Camera() : mNoCamera; }
    uint32_t RiverSegmentRebuilds() const { return mRivers ? mRivers->RebuildCount() : 0u; }
    uint32_t RegionEdgeRebuilds() const { return mEdges ? mEdges->RebuildCount() : 0u; }

    // IWorldGenView
    bool SelectCell(int x, int y) override;
    void ClearSelection() override;
    bool HasSelection() override;
    bool GetSelection(int& x, int& y) override;
    bool SetColourMode(const char* id) override;
    const char* GetColourMode() override;
    void ListColourModes(const std::function<void(const char* id)>& fn) override;
    void ListColourGroups(const std::function<void(const char* id, const char* group)>& fn) override;
    bool SetOverlayEnabled(const char* id, bool enabled) override;
    void ListOverlays(const std::function<void(const char* id, bool enabled, bool available)>& fn) override;
    void FillLegend(Json::Value& out) override;
    void ListSiteKinds(const std::function<void(const SiteKindRow&)>& fn) override;
    std::string OverlayLabel(const char* id) override;
    void ExpandGuarantee(uint32_t idCrc) override { mExpandedGuarantee = idCrc; }
    uint32_t ExpandedGuarantee() override { return mExpandedGuarantee; }
    std::string EvidenceHiddenReason() override;

    static const char* const kOverlayRivers;
    static const char* const kOverlayNeighbours;
    static const char* const kOverlayRegionEdges;   // "regions.edges" (starts off)
    static const char* const kOverlaySites;         // "sites": master toggle for every site kind (starts on)
    static const char* const kOverlayEvidence;      // "guarantee.evidence" (starts off)
    static constexpr size_t  kEvidenceLineBudget = 1500;   // evidence lines per frame (layered-debug-rendering drawer table)
    static const char* const kSiteKindPrefix;       // "sites.": per-kind toggle ids are "sites.<kind id>" (start on)
    static constexpr float   kSiteMarkerScale = 0.45f;   // marker radius = cell size * scale
    static const char* const kDefaultModeAlias;   // "terrain"
    static const char* const kViewConfigAlias;    // "json.worldgen_view" (catalogue alias of worldgen_view.json)

private:
    class DebugLayerImpl : public Dia::Debug::IVisualDebugger
    {
    public:
        explicit DebugLayerImpl(WorldGenViewHost& host) : mHost(host) {}
        Dia::Core::StringCRC GetLayerName() const override { return Dia::Core::StringCRC("worldgen.view"); }
        void Draw(Dia::Core::IDebugDraw& draw) override { mHost.Draw(draw); }
    private:
        WorldGenViewHost& mHost;
    };

    // CoW-only overlays hosted by the shared view; they draw through the host (caches and toggles live there).
    class SitesOverlay;
    class EvidenceOverlay;
    class SingleSelectionNeighbours;   // the Draoi neighbours overlay, drawn only for a one-cell selection (as before)

    void RefreshPorts();
    bool AddOverlays();
    const char* DefaultBaseId() const;
    void DrawSites(Dia::Core::IDebugDraw& draw);
    void DrawEvidence(Dia::Core::IDebugDraw& draw);
    const Draoi::HexWorld::ValidationResult* FreshEvidenceNow() const;
    uint32_t RegionColour(uint32_t slot);   // 0xRRGGBBAA from the "regions" layer's palette (the Region colour mode's)
    bool SiteKindEnabled(uint32_t kindCrc) const;
    void BuildCellDetails(uint32_t cellIndex, Dia::CellLayers::CellDetailBuilder& out);

    Draoi::HexWorld::WorldGenSession& mSession;
    Deps                              mDeps;

    Draoi::HexWorld::SharedWorldHexGrid  mOwnGrid;   // used only when Deps::sharedGrid is null
    Draoi::HexWorld::SharedWorldHexGrid& mGrid;      // re-emplaced in place by the view: the registry keeps its address
    Draoi::HexWorld::TerrainFieldOffer   mOffer;
    Draoi::HexWorld::WorldCameraController mNoCamera;   // Camera() when the view could not be created
    DebugLayerImpl mDebugLayer{ *this };

    // Overlays (declared before mView so the view is destroyed first).
    std::unique_ptr<Draoi::HexWorld::TerrainRiversOverlay>      mRivers;
    std::unique_ptr<Draoi::HexWorld::TerrainNeighboursOverlay>  mNeighbours;
    std::unique_ptr<SingleSelectionNeighbours>                  mNeighboursGate;
    std::unique_ptr<Draoi::HexWorld::TerrainRegionEdgesOverlay> mEdges;
    std::unique_ptr<Draoi::HexWorld::TerrainMarkerOverlay>      mMarkerOverlay;
    std::unique_ptr<SitesOverlay>                               mSitesOverlay;
    std::unique_ptr<EvidenceOverlay>                            mEvidenceOverlay;
    bool mOverlaysAdded = false;
    bool mDetailAdded   = false;
    bool mObservationWired = false;   // view metrics + health reporter registered (Build) and removed again (Teardown)
    std::unique_ptr<Draoi::HexWorld::HexWorldView> mView;   // null when the view config could not be loaded

    // Upload tracking.
    uint32_t mSeenUploadFrames = 0;
    uint32_t mUploadedRevision = 0;

    // Caches (rebuilt only when their key changes).
    struct SiteKindMarkers
    {
        Draoi::HexWorld::SiteKindInfo             info;
        std::vector<Draoi::HexWorld::LineSegment> lines;
    };
    std::vector<SiteKindMarkers> mSiteMarkers;      // generic: one entry per kind, no per-kind drawer code
    uint32_t mSiteRevision = 0xFFFFFFFFu;
    uint32_t mSiteGridGeneration = 0;
    std::vector<uint32_t> mRegionPalette;           // lazily resolved from the schema, else the categorical default
    // The data-declared marker overlay (session GuaranteeSpec::markerOverlay), copied when the overlays are added.
    bool mHasMarkerOverlay = false;
    Draoi::HexWorld::MarkerOverlaySpec mMarkerSpec;
    Draoi::HexWorld::GuaranteeEvidenceGeometry mEvidence;
    uint32_t mEvidenceRevision = 0xFFFFFFFFu;
    uint32_t mEvidenceEvidenceRevision = 0xFFFFFFFFu;
    uint32_t mEvidenceReportRevision = 0xFFFFFFFFu;
    uint32_t mEvidenceExpanded = 0xFFFFFFFFu;
    uint32_t mEvidenceGridGeneration = 0;
    uint32_t mExpandedGuarantee = 0;                // survives regenerate, import and size change (AC11)
    std::vector<uint32_t> mSiteKindsOff;            // kind CRCs whose "sites.<id>" toggle is off

    Json::Value mDetailCache;
    int      mDetailCell = -1;
    uint32_t mDetailRevision = 0xFFFFFFFFu;

    Json::Value mLegendCache;
    uint32_t mLegendBase = 0;
    uint32_t mLegendRevision = 0xFFFFFFFFu;
    uint32_t mLegendUploads = 0xFFFFFFFFu;
    bool     mLegendValid = false;
};

} // namespace CoW

#endif // DIA_DEBUG
