#ifdef DIA_DEBUG

#include "World/WorldGen/WorldGenViewHost.h"
#include "World/WorldGen/WorldGenPointerFrame.h"


#include "Modules/Camera2DModule.h"
#include "Modules/InputStreamModule.h"

#include <DiaCellLayers/CellPicker.h>
#include <DiaCore/FilePath/Path.h>
#include <DiaCore/FilePath/PathStore.h>
#include <DiaInput/EKey.h>
#include <DiaObservation/Health/HealthRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaValueSchema/CategoricalColours.h>
#include <DiaValueSchema/RampResolver.h>
#include <DiaValueSchema/ValueSchemaService.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

namespace CoW {

using Dia::Core::StringCRC;
using Dia::Maths::Vector2D;
using namespace Draoi::HexWorld;

namespace
{
const char* const kDetailProviderName = "Terrain";
const char* const kOwnerName          = "World Generation";   // the offering system's name (its generic per-layer detail rows)

// 0xRRGGBBAA -> "#rrggbb".
std::string Rgb(uint32_t rgba8)
{
    char buf[8];
    snprintf(buf, sizeof(buf), "#%02x%02x%02x", (rgba8 >> 24) & 0xFFu, (rgba8 >> 16) & 0xFFu, (rgba8 >> 8) & 0xFFu);
    return buf;
}

bool SameDims(GridDimensions a, GridDimensions b) { return a.width == b.width && a.height == b.height; }

std::string ResolveAlias(const char* alias)
{
    const Dia::Core::Path::Alias a(alias);
    return Dia::Core::PathStore::IsPathAliasRegistered(a) ? std::string(Dia::Core::PathStore::ResolvePathToCString(a)) : std::string();
}

// The terrain view config file lists the static layers; the extra stratum layers depend on the loaded biome registry, so they
// are appended from the offer (same sidecar key as the old host used: kExtraStrataSchemaKey).
HexWorldViewConfigResult LoadTerrainViewConfig(const std::string& configuredPath, const TerrainFieldOffer& offer,
                                               const Dia::ValueSchema::ValueSchemaService* schema)
{
    const std::string path = configuredPath.empty() ? ResolveAlias(WorldGenViewHost::kViewConfigAlias) : configuredPath;
    HexWorldViewConfigResult failed;
    if (path.empty())
    {
        DIA_LOG_ERROR("WGEN", "WorldGenViewHost: no view config (alias '%s' is not registered)", WorldGenViewHost::kViewConfigAlias);
        return failed;
    }
    std::ifstream in(path);
    Json::Value root;
    Json::CharReaderBuilder builder;
    std::string errs;
    if (!in.good() || !Json::parseFromStream(builder, in, &root, &errs))
    {
        DIA_LOG_ERROR("WGEN", "WorldGenViewHost: view config '%s' unreadable or invalid (%s)", path.c_str(), errs.c_str());
        return failed;
    }
    Json::Value& fields = root["fields"];
    if (!fields.isArray())
        fields = Json::Value(Json::arrayValue);
    const size_t prefix = std::strlen(kExtraStrataIdPrefix);
    for (uint32_t i = 0; i < offer.OfferCount(); ++i)
    {
        const FieldOffer o = offer.OfferAt(i);
        if (o.id == nullptr || std::strncmp(o.id, kExtraStrataIdPrefix, prefix) != 0)
            continue;
        Json::Value e(Json::objectValue);
        e["id"] = o.id;
        e["key"] = "strata_set";
        e["group"] = kExtraStrataGroup;
        fields.append(e);
    }
    const HexWorldOfferSource source{ &offer, kOwnerName };
    return HexWorldViewConfig::LoadFromJson(root, path.c_str(), &source, 1, schema, HexWorldViewConfig::DefaultReservedKeys());
}
} // namespace

const char* const WorldGenViewHost::kOverlayRivers     = "rivers";
const char* const WorldGenViewHost::kOverlayNeighbours = "selection.neighbours";
const char* const WorldGenViewHost::kDefaultModeAlias  = "terrain";
const char* const WorldGenViewHost::kOverlayRegionEdges = "regions.edges";
const char* const WorldGenViewHost::kOverlaySites       = "sites";
const char* const WorldGenViewHost::kSiteKindPrefix     = "sites.";
const char* const WorldGenViewHost::kOverlayEvidence      = "guarantee.evidence";
const char* const WorldGenViewHost::kViewConfigAlias    = "json.worldgen_view";

// ---- CoW-only overlays hosted by the shared view -------------------------------------------------------------------

class WorldGenViewHost::SitesOverlay : public IHexWorldOverlay
{
public:
    explicit SitesOverlay(WorldGenViewHost& host) : mHost(host) {}
    const char* Id() const override { return kOverlaySites; }
    const char* Label() const override { return "Sites"; }
    bool        DefaultEnabled() const override { return true; }
    bool        Available() const override { return mHost.mSession.Revision() > 0; }
    void        Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection&) override { mHost.DrawSites(draw); }
private:
    WorldGenViewHost& mHost;
};

class WorldGenViewHost::EvidenceOverlay : public IHexWorldOverlay
{
public:
    explicit EvidenceOverlay(WorldGenViewHost& host) : mHost(host) {}
    const char* Id() const override { return kOverlayEvidence; }
    const char* Label() const override { return "Guarantee evidence"; }
    bool        DefaultEnabled() const override { return false; }
    bool        Available() const override { return mHost.mSession.Revision() > 0; }
    void        Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection&) override { mHost.DrawEvidence(draw); }
private:
    WorldGenViewHost& mHost;
};

// The Draoi neighbours overlay outlines the first selected cell; the CoW view only ever outlined a one-cell selection.
class WorldGenViewHost::SingleSelectionNeighbours : public IHexWorldOverlay
{
public:
    SingleSelectionNeighbours(WorldGenViewHost& host, IHexWorldOverlay& inner) : mHost(host), mInner(inner) {}
    const char* Id() const override { return mInner.Id(); }
    const char* Label() const override { return mInner.Label(); }
    bool        DefaultEnabled() const override { return mInner.DefaultEnabled(); }
    bool        Available() const override { return mInner.Available(); }
    void        Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection& selection) override
    {
        const Dia::CellLayers::ICellSelectionView* view =
            mHost.mDeps.registry != nullptr ? mHost.mDeps.registry->SelectionView(&mHost.mGrid->Desc()) : nullptr;
        if (view != nullptr && view->Count() == 1)
            mInner.Draw(draw, selection);
    }
private:
    WorldGenViewHost& mHost;
    IHexWorldOverlay& mInner;
};

WorldGenViewHost::WorldGenViewHost(WorldGenSession& session, const Deps& deps)
    : mSession(session)
    , mDeps(deps)
    , mGrid(deps.sharedGrid ? *deps.sharedGrid : mOwnGrid)
    , mOffer(session)
{
    RefreshPorts();
    mGrid.SetDriven(true);   // this host choreographs size changes (the view unregisters, flushes, rebuilds, re-registers)
    if (!mGrid || !SameDims(mGrid->Dimensions(), mOffer.Dimensions()))
        mGrid.emplace(mOffer.Dimensions());

    HexWorldView::Deps vd;
    vd.registry = mDeps.registry;
    vd.cellField = mDeps.cellField;
    vd.schema = mDeps.schema;
    vd.sharedGrid = &mGrid;
    vd.registrar = mDeps.registrar;
    vd.sources.push_back(HexWorldOfferSource{ &mOffer, kOwnerName });
    vd.config = LoadTerrainViewConfig(mDeps.viewConfigPath, mOffer, mDeps.schema);
    vd.defaultLayerId = DefaultBaseId();
    vd.windowSize = mDeps.windowSize;
    vd.getCamera = mDeps.getCamera;
    vd.setCamera = mDeps.setCamera;
    vd.readInput = mDeps.readInput;
    if (vd.config.loaded)
        mView = std::make_unique<HexWorldView>(vd);
    else
        DIA_LOG_ERROR("WGEN", "WorldGenViewHost: the terrain view config resolved to no layers; the map view is unavailable");
}

WorldGenViewHost::~WorldGenViewHost()
{
    Teardown();
    mView.reset();
    mGrid.SetDriven(false);   // the owner resumes keeping the shared grid in step
}

void WorldGenViewHost::RefreshPorts()
{
    using Cluiche::AppFlow::Camera2DModule;
    using Cluiche::AppFlow::InputStreamModule;
    if (Camera2DModule* cam = mDeps.camera)
    {
        if (!mDeps.windowSize)
            mDeps.windowSize = [cam]() { return cam->GetWindowSize(); };
        if (!mDeps.getCamera)
            mDeps.getCamera = [cam](float& x, float& y, float& z)
            {
                x = cam->GetActiveCamera().GetPosition().x;
                y = cam->GetActiveCamera().GetPosition().y;
                z = cam->GetActiveCamera().GetZoom();
            };
        if (!mDeps.setCamera)
            mDeps.setCamera = [cam](float x, float y, float z)
            {
                cam->GetActiveCamera().SetPosition(Vector2D(x, y));
                cam->GetActiveCamera().SetZoom(z);
            };
    }
    if (InputStreamModule* in = mDeps.input)
    {
        if (!mDeps.readInput)
            mDeps.readInput = [in](InputSnapshot& snap)
            {
                using Dia::Input::EKey;
                snap.pointer = BuildWorldGenPointerFrame(*in);
                Draoi::HexWorld::CameraInput& c = snap.camera;
                c.keyW = in->IsKeyDown(EKey::W);
                c.keyA = in->IsKeyDown(EKey::A);
                c.keyS = in->IsKeyDown(EKey::S);
                c.keyD = in->IsKeyDown(EKey::D);
                c.keyUp = in->IsKeyDown(EKey::Up);
                c.keyDown = in->IsKeyDown(EKey::Down);
                c.keyLeft = in->IsKeyDown(EKey::Left);
                c.keyRight = in->IsKeyDown(EKey::Right);
                c.keyPlus = in->IsKeyDown(EKey::Add) || in->IsKeyDown(EKey::Equal);
                c.keyMinus = in->IsKeyDown(EKey::Subtract) || in->IsKeyDown(EKey::Dash);
                c.keyQ = in->IsKeyDown(EKey::Q);
                c.keyE = in->IsKeyDown(EKey::E);
                c.keyHome = in->WasKeyPressed(EKey::Home);
                c.wheelDelta = in->GetMouseWheelDelta();
                return true;
            };
    }
}

const char* WorldGenViewHost::DefaultBaseId() const
{
    for (uint32_t i = 0; i < WorldLayerSource::Count(); ++i)
        if (WorldLayerSource::At(i).defaultBase)
            return WorldLayerSource::At(i).id;
    return WorldLayerSource::At(0).id;
}

bool WorldGenViewHost::AddOverlays()
{
    if (mOverlaysAdded)
        return true;
    const GuaranteeSpec& spec = mSession.GetGuaranteeSpec();
    mHasMarkerOverlay = spec.hasMarkerOverlay;
    mMarkerSpec = spec.hasMarkerOverlay ? spec.markerOverlay : MarkerOverlaySpec();
    mRivers = std::make_unique<TerrainRiversOverlay>(mSession, mGrid);
    mNeighbours = std::make_unique<TerrainNeighboursOverlay>(mSession, mGrid);
    mNeighboursGate = std::make_unique<SingleSelectionNeighbours>(*this, *mNeighbours);
    mEdges = std::make_unique<TerrainRegionEdgesOverlay>(mSession, mGrid, [this](uint32_t slot) { return RegionColour(slot); });
    if (mHasMarkerOverlay)
        mMarkerOverlay = std::make_unique<TerrainMarkerOverlay>(mSession, mGrid, mMarkerSpec);
    mSitesOverlay = std::make_unique<SitesOverlay>(*this);
    mEvidenceOverlay = std::make_unique<EvidenceOverlay>(*this);
    // Registration (= draw) order of the old host: rivers, markers, evidence, neighbours, region edges, sites.
    bool ok = mView->AddOverlay(mRivers.get());
    if (mMarkerOverlay)
        ok = mView->AddOverlay(mMarkerOverlay.get()) && ok;
    ok = mView->AddOverlay(mEvidenceOverlay.get()) && ok;
    ok = mView->AddOverlay(mNeighboursGate.get()) && ok;
    ok = mView->AddOverlay(mEdges.get()) && ok;
    ok = mView->AddOverlay(mSitesOverlay.get()) && ok;
    if (!ok)
    {
        DIA_LOG_ERROR("WGEN", "WorldGenViewHost: registering overlays failed");
        return false;
    }
    mOverlaysAdded = true;
    return true;
}

bool WorldGenViewHost::Build()
{
    if (IsBuilt())
        return true;
    if (mDeps.registry == nullptr || mDeps.cellField == nullptr)
    {
        DIA_LOG_ERROR("WGEN", "WorldGenViewHost: CellLayerRegistry or CellFieldRegistry unavailable");
        return false;
    }
    if (!mView)
        return false;   // the config failure was logged at construction
    if (!AddOverlays() || !mView->Build())
        return false;
    if (!mObservationWired)
    {
        // Wiring is application code (PD-012): the view neither registers its metrics nor its health reporter itself.
        mView->RegisterMetrics(Dia::Observation::Metric::MetricRegistry::Instance());
        Dia::Observation::Health::HealthRegistry::Instance().Register(mView.get());
        mObservationWired = true;
    }
    if (!mDetailAdded)
        mDetailAdded = mView->AddDetailProvider(kDetailProviderName, fastdelegate::MakeDelegate(this, &WorldGenViewHost::BuildCellDetails));
    mSeenUploadFrames = 0;
    mUploadedRevision = 0;
    return true;
}

void WorldGenViewHost::Teardown()
{
    if (mView && mObservationWired)
    {
        Dia::Observation::Health::HealthRegistry::Instance().Unregister(mView.get());
        mView->UnregisterMetrics(Dia::Observation::Metric::MetricRegistry::Instance());
        mObservationWired = false;
    }
    if (mView)
        mView->Teardown();
}

void WorldGenViewHost::OnSizeChanged()
{
    if (!mView)
        return;
    const GridDimensions target = mOffer.Dimensions();
    if (SameDims(target, mGrid->Dimensions()))
        return;

    int selX = 0, selY = 0;
    const bool hadSelection = IsBuilt() && GetSelection(selX, selY);
    mDetailCell = -1;
    mLegendValid = false;
    mView->OnSizeChanged();   // rebuilds the grid in place and re-registers the layers; the base layer is kept
    if (IsBuilt())
    {
        if (hadSelection && selX < target.width && selY < target.height)
            SelectCell(selX, selY);
        DIA_LOG_INFO("WGEN", "WorldGenViewHost: grid rebuilt for %dx%d%s", target.width, target.height,
            hadSelection ? (HasSelection() ? " (selection kept)" : " (selection cleared)") : "");
    }
}

void WorldGenViewHost::Update(const Dia::SimTime::SimTimeContext& ctx)
{
    if (!IsBuilt())
        return;
    OnSizeChanged();
    mView->Update(ctx);
}

void WorldGenViewHost::Draw(Dia::Core::IDebugDraw& draw)
{
    if (!IsBuilt())
        return;
    OnSizeChanged();   // a Tick may have changed the size since the last Update
    mView->Draw(draw);
    if (mView->UploadCount() != mSeenUploadFrames)
    {
        mSeenUploadFrames = mView->UploadCount();
        mUploadedRevision = static_cast<uint32_t>(WorldLayerSource::Version(mSession));
    }
}

// ---- Overlays ----------------------------------------------------------------------------------------------------

// The "regions" layer's own palette (what the Region colour mode paints): the schema's resolved enum colours, else the
// categorical default the schema loader would assign. Region edges therefore always match the tiles.
uint32_t WorldGenViewHost::RegionColour(uint32_t slot)
{
    if (mRegionPalette.empty())
    {
        mRegionPalette.assign(kRegionPaletteSlots, 0x808080FFu);
        bool resolved = false;
        if (mDeps.schema != nullptr)
        {
            const WorldLayerDesc* wd = WorldLayerSource::Find("worldgen.regions");
            const Dia::ValueSchema::ValueInfo* info = wd ? mDeps.schema->Find(StringCRC(wd->schemaKey)) : nullptr;
            if (info != nullptr)
            {
                Dia::ValueSchema::RampResolver resolver(*mDeps.schema);
                const Dia::ValueSchema::ResolvedPalette pal = resolver.ResolvePalette(*info);
                for (uint32_t i = 0; i < kRegionPaletteSlots && i < pal.mEntries.Size(); ++i)
                    mRegionPalette[i] = pal.mEntries[i].mRgba8;
                resolved = true;
            }
        }
        if (!resolved)
        {
            for (uint32_t i = 0; i < kRegionPaletteSlots; ++i)
            {
                const char* hex = Dia::ValueSchema::GetCategoricalColour(i);
                mRegionPalette[i] = (static_cast<uint32_t>(std::strtoul(hex + 1, nullptr, 16)) << 8) | 0xFFu;
            }
        }
    }
    return mRegionPalette[slot % kRegionPaletteSlots];
}

const ValidationResult* WorldGenViewHost::FreshEvidenceNow() const
{
    // A failed run that kept the previous world hides all evidence until a Validate runs after the failure.
    if (mSession.EvidenceHiddenByFailure())
        return nullptr;
    return FreshEvidence(mSession.LastReport(), &mSession.Evidence(), mSession.EvidenceRevision(), mSession.Revision());
}

std::string WorldGenViewHost::EvidenceHiddenReason()
{
    if (mSession.Revision() == 0)
        return std::string();
    if (FreshEvidenceNow() != nullptr)
    {
        if (mEvidenceRevision == mSession.Revision() && mEvidence.LineCount() > kEvidenceLineBudget)
            return "Evidence truncated: too many lines to draw (failure marks are drawn first)";
        return std::string();
    }
    if (mSession.IsImported())
        return "Evidence hidden: imported world has no report (run Validate)";
    const GenerationReport* report = mSession.LastReport();
    if (mSession.EvidenceHiddenByFailure() || (report != nullptr && report->outcome != GenerationOutcome::Success))
        return "Evidence hidden: last generation failed (see Validation)";
    return "Evidence hidden: the world changed since it was validated (run Validate)";
}

void WorldGenViewHost::DrawEvidence(Dia::Core::IDebugDraw& draw)
{
    if (mSession.Revision() == 0)
        return;
    const ValidationResult* ev = FreshEvidenceNow();
    if (ev == nullptr)
        return;   // stale, imported or failed: nothing to draw (the panel shows EvidenceHiddenReason)
    if (mEvidenceRevision != mSession.Revision() || mEvidenceGridGeneration != mGrid.Generation() ||
        mEvidenceEvidenceRevision != mSession.EvidenceRevision() || mEvidenceReportRevision != mSession.ReportRevision() ||
        mEvidenceExpanded != mExpandedGuarantee)
    {
        mEvidence = BuildGuaranteeEvidence(ev, *mGrid, mExpandedGuarantee);
        mEvidenceRevision = mSession.Revision();
        mEvidenceGridGeneration = mGrid.Generation();
        mEvidenceEvidenceRevision = mSession.EvidenceRevision();
        mEvidenceReportRevision = mSession.ReportRevision();
        mEvidenceExpanded = mExpandedGuarantee;
    }
    size_t budget = kEvidenceLineBudget;   // keeps the worst case inside DebugFrameData's geometry budget
    const Dia::Core::RGBA path(80, 220, 120, 255);
    const Dia::Core::RGBA bad(255, 60, 60, 255);
    // Violation marks first so long proof paths can never starve the failure marks.
    for (const ViolatingCellMark& v : mEvidence.violations)
    {
        for (const LineSegment& s : v.outline)
            if (budget > 0) { draw.RequestDraw(s.a, s.b, bad); --budget; }
        for (const LineSegment& s : v.cross)
            if (budget > 0) { draw.RequestDraw(s.a, s.b, bad); --budget; }
    }
    for (const EvidencePolyline& p : mEvidence.polylines)
    {
        for (size_t i = 1; i < p.points.size() && budget > 0; ++i, --budget)
            draw.RequestDraw(p.points[i - 1], p.points[i], path);
    }
}

bool WorldGenViewHost::SiteKindEnabled(uint32_t kindCrc) const
{
    return std::find(mSiteKindsOff.begin(), mSiteKindsOff.end(), kindCrc) == mSiteKindsOff.end();
}

void WorldGenViewHost::DrawSites(Dia::Core::IDebugDraw& draw)
{
    if (mSession.Revision() == 0)
        return;
    // The kind list can change between generations (registry edits), so it is part of the cache key.
    const std::vector<SiteKindInfo> kinds = Draoi::HexWorld::ListSiteKinds(mSession.Registry());
    bool same = mSiteRevision == mSession.Revision() && mSiteGridGeneration == mGrid.Generation() && kinds.size() == mSiteMarkers.size();
    for (size_t i = 0; same && i < kinds.size(); ++i)
    {
        const SiteKindInfo& a = kinds[i];
        const SiteKindInfo& b = mSiteMarkers[i].info;
        same = a.kindCrc == b.kindCrc && a.debugColour == b.debugColour && a.debugShape == b.debugShape;
    }
    if (!same)
    {
        mSiteMarkers.clear();
        const float radius = mGrid->CellSize() * kSiteMarkerScale;
        for (const SiteKindInfo& k : kinds)
            mSiteMarkers.push_back({ k, BuildSiteMarkers(mSession.World(), *mGrid, k.kindCrc, k.debugShape, radius) });
        mSiteRevision = mSession.Revision();
        mSiteGridGeneration = mGrid.Generation();
    }
    for (const SiteKindMarkers& m : mSiteMarkers)
    {
        if (!SiteKindEnabled(m.info.kindCrc))
            continue;
        const uint32_t c = m.info.debugColour;
        const Dia::Core::RGBA colour(static_cast<uint8_t>((c >> 16) & 0xFFu), static_cast<uint8_t>((c >> 8) & 0xFFu),
                                     static_cast<uint8_t>(c & 0xFFu), 255);
        for (const LineSegment& s : m.lines)
            draw.RequestDraw(s.a, s.b, colour);
    }
}

// ---- Detail provider ---------------------------------------------------------------------------------------------

void WorldGenViewHost::BuildCellDetails(uint32_t cellIndex, Dia::CellLayers::CellDetailBuilder& out)
{
    const int index = static_cast<int>(cellIndex);
    if (mDetailCell != index || mDetailRevision != mSession.Revision())
    {
        Json::Value args(Json::objectValue);
        args["index"] = index;
        mDetailCache = mSession.Cell(args);
        mDetailCell = index;
        mDetailRevision = mSession.Revision();
    }
    const Json::Value& c = mDetailCache;
    if (!c.isObject() || !c["success"].asBool())
        return;
    char text[48];
    out.Section("Terrain");
    snprintf(text, sizeof(text), "%d,%d", c["x"].asInt(), c["y"].asInt());
    out.Row("Cell", text);
    out.Row("Terrain", c["terrain"].asCString());
    out.RowValue(StringCRC("cow.worldgen.layers/elevation"), c["elevation"].asFloat());
    out.RowValue(StringCRC("cow.worldgen.layers/latitude"), c["latitude"].asFloat());
    out.Row("Water source", c["waterSource"].asCString());
    out.Row("Stratum", c["stratum"].asCString());
    snprintf(text, sizeof(text), "%u", c["landmass"].asUInt());
    out.Row("Landmass", text);
    if (c["downstream"].isNull())
        out.Row("Downstream", "none");
    else
    {
        snprintf(text, sizeof(text), "%u", c["downstream"].asUInt());
        out.Row("Downstream", text);
    }
}

// ---- IWorldGenView -----------------------------------------------------------------------------------------------

bool WorldGenViewHost::SelectCell(int x, int y)
{
    return mView && mView->SelectCell(x, y);
}

void WorldGenViewHost::ClearSelection()
{
    if (mView)
        mView->ClearSelection();
}

bool WorldGenViewHost::HasSelection()
{
    int x, y;
    return GetSelection(x, y);
}

bool WorldGenViewHost::GetSelection(int& x, int& y)
{
    return mView && mView->GetSelection(x, y);
}

bool WorldGenViewHost::SetColourMode(const char* id)
{
    if (!IsBuilt() || id == nullptr)
        return false;
    const char* resolved = (std::strcmp(id, kDefaultModeAlias) == 0) ? DefaultBaseId() : id;
    return mView->SetLayer(resolved);
}

const char* WorldGenViewHost::GetColourMode()
{
    if (IsBuilt())
    {
        const char* active = mView->ActiveLayer();
        if (active[0] != '\0')
            return active;
    }
    return DefaultBaseId();
}

void WorldGenViewHost::ListColourModes(const std::function<void(const char* id)>& fn)
{
    if (mView)
        mView->ListLayers([&fn](const HexWorldView::LayerInfo& l) { fn(l.id); });
}

void WorldGenViewHost::ListColourGroups(const std::function<void(const char* id, const char* group)>& fn)
{
    if (mView)
        mView->ListLayers([&fn](const HexWorldView::LayerInfo& l) { fn(l.id, l.group); });
}

bool WorldGenViewHost::SetOverlayEnabled(const char* id, bool enabled)
{
    if (!IsBuilt() || id == nullptr)
        return false;
    const size_t prefix = std::strlen(kSiteKindPrefix);
    if (std::strncmp(id, kSiteKindPrefix, prefix) == 0)
    {
        for (const SiteKindInfo& k : Draoi::HexWorld::ListSiteKinds(mSession.Registry()))
        {
            if (std::strcmp(k.id, id + prefix) != 0)
                continue;
            const auto it = std::find(mSiteKindsOff.begin(), mSiteKindsOff.end(), k.kindCrc);
            if (enabled && it != mSiteKindsOff.end())
                mSiteKindsOff.erase(it);
            else if (!enabled && it == mSiteKindsOff.end())
                mSiteKindsOff.push_back(k.kindCrc);
            return true;
        }
        return false;
    }
    if (std::strcmp(id, kOverlayRivers) != 0 && std::strcmp(id, kOverlayNeighbours) != 0 &&
        std::strcmp(id, kOverlayRegionEdges) != 0 && std::strcmp(id, kOverlaySites) != 0 &&
        std::strcmp(id, kOverlayEvidence) != 0 &&
        !(mHasMarkerOverlay && std::strcmp(id, mMarkerSpec.overlayId.c_str()) == 0))
        return false;
    const StringCRC crc(id);
    if (Viewer()->IsOverlayEnabled(crc) != enabled)
        return Viewer()->ToggleOverlay(crc);
    return true;
}

void WorldGenViewHost::ListOverlays(const std::function<void(const char* id, bool enabled, bool available)>& fn)
{
    if (!IsBuilt())
        return;
    const bool hasWorld = mSession.Revision() > 0;
    fn(kOverlayRivers, Viewer()->IsOverlayEnabled(StringCRC(kOverlayRivers)), hasWorld);
    fn(kOverlayNeighbours, Viewer()->IsOverlayEnabled(StringCRC(kOverlayNeighbours)), HasSelection());
    const bool fresh = hasWorld && mSession.RegionsFresh();   // regions and sites exist only after a Regenerate
    fn(kOverlayRegionEdges, Viewer()->IsOverlayEnabled(StringCRC(kOverlayRegionEdges)), fresh);
    fn(kOverlaySites, Viewer()->IsOverlayEnabled(StringCRC(kOverlaySites)), fresh);
    std::string toggle;
    for (const SiteKindInfo& k : Draoi::HexWorld::ListSiteKinds(mSession.Registry()))
    {
        toggle = kSiteKindPrefix;
        toggle += k.id;
        fn(toggle.c_str(), SiteKindEnabled(k.kindCrc), fresh);
    }
    if (mHasMarkerOverlay)
        fn(mMarkerSpec.overlayId.c_str(), Viewer()->IsOverlayEnabled(StringCRC(mMarkerSpec.overlayId.c_str())),
           fresh && mSession.World().sites.Count(StringCRC(mMarkerSpec.kind.c_str())) > 0);
    fn(kOverlayEvidence, Viewer()->IsOverlayEnabled(StringCRC(kOverlayEvidence)), hasWorld && FreshEvidenceNow() != nullptr);
}

std::string WorldGenViewHost::OverlayLabel(const char* id)
{
    if (id == nullptr)
        return std::string();
    if (std::strcmp(id, kOverlayRivers) == 0)         return "Rivers";
    if (std::strcmp(id, kOverlayNeighbours) == 0)     return "Neighbours 0-5";
    if (std::strcmp(id, kOverlayRegionEdges) == 0)    return "Region edges";
    if (std::strcmp(id, kOverlaySites) == 0)          return "Sites";
    if (mHasMarkerOverlay && std::strcmp(id, mMarkerSpec.overlayId.c_str()) == 0)  return mMarkerSpec.label;
    if (std::strcmp(id, kOverlayEvidence) == 0)       return "Guarantee evidence";
    const size_t prefix = std::strlen(kSiteKindPrefix);
    if (std::strncmp(id, kSiteKindPrefix, prefix) == 0)
        for (const SiteKindInfo& k : Draoi::HexWorld::ListSiteKinds(mSession.Registry()))
            if (std::strcmp(k.id, id + prefix) == 0)
                return std::string("Sites ") + k.displayName;
    return id;
}

void WorldGenViewHost::ListSiteKinds(const std::function<void(const SiteKindRow&)>& fn)
{
    std::string toggle;
    for (const SiteKindInfo& k : Draoi::HexWorld::ListSiteKinds(mSession.Registry()))
    {
        toggle = kSiteKindPrefix;
        toggle += k.id;
        SiteKindRow row;
        row.overlay = toggle.c_str();
        row.info = &k;
        row.enabled = SiteKindEnabled(k.kindCrc);
        row.count = mSession.World().sites.Count(k.Kind());
        fn(row);
    }
}

void WorldGenViewHost::FillLegend(Json::Value& out)
{
    out = Json::Value(Json::nullValue);
    if (!IsBuilt())
        return;
    const uint32_t base = Viewer()->ActiveBase().Value();
    const uint32_t uploads = mView->UploadCount();
    if (!mLegendValid || mLegendBase != base || mLegendRevision != mSession.Revision() || mLegendUploads != uploads)
    {
        mLegendCache = Json::Value(Json::nullValue);
        Json::Value state(Json::objectValue);
        Viewer()->GetJSONState(state);
        const Json::Value& l = state["legend"];
        if (l.isObject() && l["available"].asBool())
        {
            if (l["category"].asBool())
            {
                mLegendCache = Json::Value(Json::arrayValue);
                for (const Json::Value& sw : l["swatches"])
                {
                    Json::Value e(Json::objectValue);
                    e["label"] = sw["label"];
                    e["colour"] = Rgb(sw["rgba"].asUInt());
                    mLegendCache.append(e);
                }
            }
            else
            {
                mLegendCache = Json::Value(Json::objectValue);
                mLegendCache["min"] = l["min"];
                mLegendCache["max"] = l["max"];
                mLegendCache["ramp"] = l["ramp"];
                mLegendCache["unit"] = l["unit"];
                Json::Value stops(Json::arrayValue);
                for (const Json::Value& st : l["stops"])
                {
                    Json::Value e(Json::objectValue);
                    e["t"] = st["t"];
                    e["colour"] = Rgb(st["rgba"].asUInt());
                    stops.append(e);
                }
                mLegendCache["stops"] = stops;
            }
        }
        mLegendBase = base;
        mLegendRevision = mSession.Revision();
        mLegendUploads = uploads;
        mLegendValid = true;
    }
    out = mLegendCache;
}

} // namespace CoW

#endif // DIA_DEBUG
