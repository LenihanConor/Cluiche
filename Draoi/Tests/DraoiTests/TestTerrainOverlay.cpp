// Spec: docs/specs/features/draoi/extract-hexworld-view.md ("What moves, what stays"), plan task 7 part A.
// Terrain overlays draw the same primitives as the WorldOverlayGeometry helpers (which the application view host also draws).
#include <gtest/gtest.h>

#include <DiaCellLayers/Testing/FakeDebugDraw.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaMaths/Core/RandomStream.h>
#include <DraoiHexWorld/SharedWorldHexGrid.h>
#include <DraoiHexWorldTerrain/TerrainOverlays.h>
#include <DraoiHexWorldTerrain/Testing/SessionDrive.h>
#include <DraoiHexWorldTerrain/Testing/TerrainTestHost.h>
#include <DraoiHexWorldTerrain/Testing/TestNodeKinds.h>

#include <string>

using namespace Draoi::HexWorld;
using Dia::CellLayers::Testing::FakeDebugDraw;
using Dia::Core::RGBA;

namespace
{
struct RecordingDraw : public FakeDebugDraw
{
    struct Text { Dia::Maths::Vector2D at; std::string text; float size; RGBA colour; };
    std::vector<Text> texts;
    void RequestDrawText(const Dia::Maths::Vector2D& p, const char* t, float s, RGBA c) override { texts.push_back({ p, t, s, c }); }
};

// Three well-spaced sites of the neutral spec's marker kind (Draoi.Site.C), so the marker overlay has something to draw.
class SpacedPlacer : public ISitePlacer
{
public:
    SpacedPlacer() : mInfo(MakeSiteKindInfo(Dia::Core::StringCRC("Draoi.Site.C"), "Draoi.Site.C", 0xFF00FF, SiteShape::Ring)) {}
    const SiteKindInfo& Info() const override { return mInfo; }
    std::span<const Dia::Core::StringCRC> DependsOn() const override { return {}; }
    PlaceResult Place(const PlacementContext&, Dia::Maths::RandomStream&, SiteSet& out) override
    {
        for (uint32_t cell : { 300u, 1200u, 2200u })
        {
            Site s;
            s.kindCrc = mInfo.kindCrc;
            s.cell = cell;
            out.Add(s);
        }
        return PlaceResult::Ok();
    }
private:
    SiteKindInfo mInfo;
};

struct Rig
{
    SpacedPlacer                          placer;
    SiteRegistry                          sites;
    Draoi::HexWorld::Testing::TestSession session;
    Dia::Maths::RandomStream              rng{ 1 };
    SharedWorldHexGrid                    grid;

    explicit Rig(bool generate = true, bool withSites = false)
    {
        if (withSites)
        {
            sites.Register(&placer);
            session.SetSiteRegistry(&sites);
        }
        if (generate)
            Regenerate(1);
        else
            grid.EnsureDims(session.Dimensions());
    }
    void Regenerate(uint32_t seed)
    {
        Json::Value args(Json::objectValue);
        args["seed"] = seed;
        session.Regenerate(args);
        EXPECT_TRUE(Testing::TickUntilIdle(session, rng));
        EXPECT_EQ(session.State(), WorldGenState::Complete);
        grid.EnsureDims(session.World().dimensions);
    }
};

const OverlaySelection kNoSel{ false, 0 };

bool SameColour(RGBA a, RGBA b) { return a == b; }
}

// ---- Rivers ----

TEST(TerrainOverlayRivers, DefaultsAreOnAndAvailableOnlyOnceAWorldExists)
{
    Rig r(false);
    TerrainRiversOverlay o(r.session, r.grid);
    EXPECT_STREQ(o.Id(), "rivers");
    EXPECT_STREQ(o.Label(), "Rivers");
    EXPECT_TRUE(o.DefaultEnabled());
    EXPECT_FALSE(o.Available());
    RecordingDraw draw;
    o.Draw(draw, kNoSel);
    EXPECT_TRUE(draw.lines.empty());
    r.Regenerate(1);
    EXPECT_TRUE(o.Available());
}

TEST(TerrainOverlayRivers, DrawsOneBlueLinePerGeometrySegmentAndCachesPerRevision)
{
    Rig r;
    TerrainRiversOverlay o(r.session, r.grid);
    const std::vector<LineSegment> expected = BuildRiverSegments(r.session.World(), *r.grid);
    ASSERT_GT(expected.size(), 0u);
    RecordingDraw draw;
    o.Draw(draw, kNoSel);
    ASSERT_EQ(draw.lines.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_FLOAT_EQ(draw.lines[i].a.x, expected[i].a.x);
        EXPECT_FLOAT_EQ(draw.lines[i].b.y, expected[i].b.y);
        EXPECT_TRUE(SameColour(draw.lines[i].colour, RGBA(70, 150, 255, 255)));
    }
    for (int i = 0; i < 10; ++i) o.Draw(draw, kNoSel);
    EXPECT_EQ(o.RebuildCount(), 1u);
    r.Regenerate(4242);
    o.Draw(draw, kNoSel);
    EXPECT_EQ(o.RebuildCount(), 2u);
}

// ---- Neighbours ----

TEST(TerrainOverlayNeighbours, DefaultsAreOnAndDrawNothingWithoutASelection)
{
    Rig r;
    TerrainNeighboursOverlay o(r.session, r.grid);
    EXPECT_STREQ(o.Id(), "selection.neighbours");
    EXPECT_STREQ(o.Label(), "Neighbours 0-5");
    EXPECT_TRUE(o.DefaultEnabled());
    RecordingDraw draw;
    o.Draw(draw, kNoSel);
    EXPECT_TRUE(draw.lines.empty());
    EXPECT_TRUE(draw.texts.empty());
}

TEST(TerrainOverlayNeighbours, InteriorCellDrawsTheNeighbourOutlinesAndSixWhiteLabels)
{
    Rig r;
    TerrainNeighboursOverlay o(r.session, r.grid);
    const GridDimensions d = r.grid->Dimensions();
    const int cell = (d.height / 2) * d.width + d.width / 2;
    const NeighbourOutline expected = BuildNeighbourOutline(*r.grid, cell);
    RecordingDraw draw;
    o.Draw(draw, OverlaySelection{ true, static_cast<uint32_t>(cell) });
    ASSERT_EQ(draw.lines.size(), expected.neighbourOutlines.size());
    ASSERT_GT(draw.lines.size(), 0u);
    for (size_t i = 0; i < draw.lines.size(); ++i)
    {
        EXPECT_FLOAT_EQ(draw.lines[i].a.x, expected.neighbourOutlines[i].a.x);
        EXPECT_TRUE(SameColour(draw.lines[i].colour, RGBA(255, 220, 0, 255)));
    }
    ASSERT_EQ(draw.texts.size(), 6u);
    for (int k = 0; k < 6; ++k)
    {
        EXPECT_EQ(draw.texts[k].text, std::string(1, static_cast<char>('0' + k)));
        EXPECT_FLOAT_EQ(draw.texts[k].size, 12.0f);
        EXPECT_TRUE(SameColour(draw.texts[k].colour, RGBA(255, 255, 255, 255)));
        EXPECT_FLOAT_EQ(draw.texts[k].at.x, expected.labelAnchor[k].x);
    }
}

TEST(TerrainOverlayNeighbours, CornerCellLabelsOnlyInBoundsNeighboursAndOutOfRangeSelectionDrawsNothing)
{
    Rig r;
    TerrainNeighboursOverlay o(r.session, r.grid);
    const NeighbourOutline expected = BuildNeighbourOutline(*r.grid, 0);
    int labelled = 0;
    for (int k = 0; k < 6; ++k) labelled += expected.hasLabel[k] ? 1 : 0;
    ASSERT_LT(labelled, 6);
    RecordingDraw draw;
    o.Draw(draw, OverlaySelection{ true, 0 });
    EXPECT_EQ(static_cast<int>(draw.texts.size()), labelled);

    RecordingDraw none;
    o.Draw(none, OverlaySelection{ true, r.grid->CellCount() + 10u });
    EXPECT_TRUE(none.lines.empty());
    EXPECT_TRUE(none.texts.empty());
}

// ---- Region edges ----

TEST(TerrainOverlayRegionEdges, DefaultsAreOffAndAvailableOnlyWhenRegionsAreFresh)
{
    Rig r(false);
    TerrainRegionEdgesOverlay o(r.session, r.grid, nullptr);
    EXPECT_STREQ(o.Id(), "regions.edges");
    EXPECT_STREQ(o.Label(), "Region edges");
    EXPECT_FALSE(o.DefaultEnabled());
    EXPECT_FALSE(o.Available());
    r.Regenerate(1);
    EXPECT_EQ(o.Available(), r.session.RegionsFresh());
    EXPECT_TRUE(r.session.RegionsFresh());
}

TEST(TerrainOverlayRegionEdges, DrawsEveryColouredEdgeInThePaletteColourAndCachesPerRevision)
{
    Rig r;
    ASSERT_TRUE(r.session.RegionsFresh());
    TerrainRegionEdgesOverlay o(r.session, r.grid, [](uint32_t slot) { return ((slot * 37u) << 24) | 0x00112233u | 0xFFu; });
    const std::vector<RegionEdge> expected = BuildColouredRegionEdges(r.session.World(), *r.grid);
    ASSERT_GT(expected.size(), 0u);
    RecordingDraw draw;
    o.Draw(draw, kNoSel);
    ASSERT_EQ(draw.lines.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_FLOAT_EQ(draw.lines[i].a.x, expected[i].seg.a.x);
        EXPECT_FLOAT_EQ(draw.lines[i].b.x, expected[i].seg.b.x);
        EXPECT_EQ(draw.lines[i].colour.R(), static_cast<uint8_t>((expected[i].colourSlot * 37u) & 0xFFu));
        EXPECT_EQ(draw.lines[i].colour.A(), 255);
    }
    for (int i = 0; i < 10; ++i) o.Draw(draw, kNoSel);
    EXPECT_EQ(o.RebuildCount(), 1u);
    r.Regenerate(999);
    o.Draw(draw, kNoSel);
    EXPECT_EQ(o.RebuildCount(), 2u);
}

TEST(TerrainOverlayRegionEdges, WithoutAPaletteEdgesFallBackToGreyAndNoWorldDrawsNothing)
{
    Rig r;
    TerrainRegionEdgesOverlay o(r.session, r.grid, nullptr);
    RecordingDraw draw;
    o.Draw(draw, kNoSel);
    ASSERT_GT(draw.lines.size(), 0u);
    EXPECT_TRUE(SameColour(draw.lines[0].colour, RGBA(0x80, 0x80, 0x80, 0xFF)));

    Rig empty(false);
    TerrainRegionEdgesOverlay none(empty.session, empty.grid, nullptr);
    RecordingDraw nothing;
    none.Draw(nothing, kNoSel);
    EXPECT_TRUE(nothing.lines.empty());
}

// ---- Markers ----

TEST(TerrainOverlayMarkers, IdLabelAndDefaultsComeFromTheGuaranteeSpec)
{
    Rig r(false);
    const GuaranteeSpec& spec = r.session.GetGuaranteeSpec();
    ASSERT_TRUE(spec.hasMarkerOverlay);
    TerrainMarkerOverlay o(r.session, r.grid, spec.markerOverlay);
    EXPECT_EQ(std::string(o.Id()), spec.markerOverlay.overlayId);
    EXPECT_EQ(std::string(o.Label()), spec.markerOverlay.label);
    EXPECT_FALSE(o.DefaultEnabled());
    EXPECT_FALSE(o.Available());
    RecordingDraw draw;
    o.Draw(draw, kNoSel);
    EXPECT_TRUE(draw.lines.empty());
}

TEST(TerrainOverlayMarkers, DrawsEveryMarkerAndRingLineColouredByViolationAndCachesPerRevision)
{
    Rig r(true, true);
    const MarkerOverlaySpec& spec = r.session.GetGuaranteeSpec().markerOverlay;
    TerrainMarkerOverlay o(r.session, r.grid, spec);
    ASSERT_GT(r.session.World().sites.Count(Dia::Core::StringCRC(spec.kind.c_str())), 0);
    ASSERT_TRUE(o.Available());

    // Same inputs the host derives: the fresh evidence's spacing result, else the spec's fallback ring.
    const ValidationResult* ev = r.session.EvidenceHiddenByFailure()
        ? nullptr
        : FreshEvidence(r.session.LastReport(), &r.session.Evidence(), r.session.EvidenceRevision(), r.session.Revision());
    const GuaranteeResult* spacing = ev ? ev->Find(Dia::Core::StringCRC(spec.spacingGuarantee.c_str())) : nullptr;
    float param = spec.fallbackRing;
    if (spacing != nullptr)
        for (const Measurement& m : spacing->measurements)
            if (m.keyCrc == MeasurementKeys::MinimumSpacing().Value())
                param = m.value;
    const std::vector<MarkerRing> expected = BuildMarkers(r.session.World(), *r.grid, Dia::Core::StringCRC(spec.kind.c_str()).Value(),
                                                          param, spacing, r.grid->CellSize() * kTerrainSiteMarkerScale);
    size_t lines = 0;
    for (const MarkerRing& m : expected) lines += m.marker.size() + m.ring.size();
    ASSERT_GT(lines, 0u);

    RecordingDraw draw;
    o.Draw(draw, kNoSel);
    ASSERT_EQ(draw.lines.size(), lines);
    size_t at = 0;
    for (const MarkerRing& m : expected)
    {
        for (const LineSegment& s : m.marker)
        {
            EXPECT_FLOAT_EQ(draw.lines[at].a.x, s.a.x);
            EXPECT_TRUE(SameColour(draw.lines[at].colour, m.violating ? RGBA(255, 60, 60, 255) : RGBA(255, 205, 60, 255)));
            ++at;
        }
        for (const LineSegment& s : m.ring)
        {
            EXPECT_FLOAT_EQ(draw.lines[at].b.y, s.b.y);
            EXPECT_TRUE(SameColour(draw.lines[at].colour, m.violating ? RGBA(255, 60, 60, 255) : RGBA(120, 170, 255, 255)));
            ++at;
        }
    }
    for (int i = 0; i < 10; ++i) o.Draw(draw, kNoSel);
    EXPECT_EQ(o.RebuildCount(), 1u);
    r.Regenerate(999);
    o.Draw(draw, kNoSel);
    EXPECT_EQ(o.RebuildCount(), 2u);
}
