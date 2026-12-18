// The hex world view is DIA_DEBUG only.
#ifdef DIA_DEBUG
// Spec: docs/specs/features/draoi/extract-hexworld-view.md (AC 1, 5, 10, 11, 14; task 4)
// HexWorldView over fakes: a fake sim (FakeHexWorldFieldOffer), in-process CellLayerRegistry + CellFieldRegistry,
// FakeMirrorRegistrar, FakeDebugDraw and port lambdas. No game code, no modules.
#include <gtest/gtest.h>

#include <DraoiHexWorldView/HexWorldView.h>
#include <DraoiHexWorld/Testing/FakeHexWorldFieldOffer.h>
#include <DraoiHexWorld/Testing/FakeHexWorldOverlay.h>
#include <DiaCellLayers/CellPicker.h>

#include <DiaCellLayers/Testing/CellLayerTestSupport.h>
#include <DiaCellLayers/Testing/FakeDebugDraw.h>
#include <DiaCellLayers/Testing/FakeMirrorRegistrar.h>

#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace Draoi::HexWorld;
using Dia::CellLayers::Testing::FakeDebugDraw;
using Dia::CellLayers::Testing::FakeMirrorRegistrar;
using Dia::Maths::Vector2D;

namespace
{
Json::Value Parse(const char* text)
{
    Json::Value v;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(text);
    EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
    return v;
}

Dia::SimTime::SimTimeContext Ctx()
{
    return Dia::SimTime::SimTimeContext{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::CreateFromSeconds(1.0f / 60.0f), 0, 1.0f, false };
}

const char* kBothFields = R"({"fields":[{"id":"fake.height"},{"id":"fake.biome","hotkey":"b"}]})";

// Records every CellField request of a frame (FakeDebugDraw keeps only the last).
struct RecordingDraw : public FakeDebugDraw
{
    std::vector<Dia::Core::CellFieldDrawRequest> requests;
    uint32_t dropped = 0;
    uint32_t DroppedCount() const override { return dropped; }
    void RequestDrawCellField(const Dia::Core::CellFieldDrawRequest& r) override { FakeDebugDraw::RequestDrawCellField(r); requests.push_back(r); }
};

struct Rig
{
    FakeHexWorldFieldOffer sim{ { 8, 6 } };
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    FakeMirrorRegistrar registrar;
    RecordingDraw draw;
    double nowMs = 0.0;   // injected wall clock
    Vector2D window{ 1280.0f, 720.0f };
    float camX = -1, camY = -1, camZoom = -1;
    uint32_t setCameraCalls = 0;
    HexWorldView::InputSnapshot input;
    bool haveInput = false;
    std::unique_ptr<HexWorldView> view;

    explicit Rig(const char* configJson = kBothFields, SharedWorldHexGrid* shared = nullptr, bool build = true)
    {
        Dia::CellLayers::Testing::FakePuId() = 1;
        HexWorldView::Deps d;
        d.registry = &registry;
        d.cellField = &cellField;
        d.sharedGrid = shared;
        d.registrar = &registrar;
        d.sources.push_back({ &sim, "Fake" });
        d.config = HexWorldViewConfig::LoadFromJson(Parse(configJson), "test_view.json", d.sources.data(),
            static_cast<uint32_t>(d.sources.size()), nullptr, HexWorldViewConfig::DefaultReservedKeys());
        d.defaultLayerId = "fake.height";
        d.windowSize = [this]() { return window; };
        d.getCamera = [this](float& x, float& y, float& z) { x = camX; y = camY; z = camZoom; };
        d.setCamera = [this](float x, float y, float z) { camX = x; camY = y; camZoom = z; ++setCameraCalls; };
        d.wallClockMs = [this]() { return nowMs; };
        d.readInput = [this](HexWorldView::InputSnapshot& s) { s = input; return haveInput; };
        view = std::make_unique<HexWorldView>(d);
        if (build) { EXPECT_TRUE(view->Build()); }
    }

    // Pixel at the centre of cell (x, y) under the view's current camera (asserts the picker agrees).
    Vector2D PixelOf(int x, int y)
    {
        const uint32_t idx = static_cast<uint32_t>(y * view->Grid().Dimensions().width + x);
        const Vector2D c = view->Grid().CellCenter(idx);
        const auto& cam = view->Camera().State();
        Vector2D px(window.x * 0.5f + (c.x - cam.centreX) * cam.zoom, window.y * 0.5f + (c.y - cam.centreY) * cam.zoom);
        Dia::CellLayers::CellPickerView pv;
        pv.viewportWidth = window.x; pv.viewportHeight = window.y;
        pv.cameraX = cam.centreX; pv.cameraY = cam.centreY; pv.zoom = cam.zoom;
        const auto picked = Dia::CellLayers::CellPicker::Pick(pv, px.x, px.y, view->Grid().Desc());
        EXPECT_TRUE(picked.valid);
        EXPECT_EQ(picked.index, idx);
        return px;
    }

    // A left click at pixel p: press frame, then release frame (the viewer selects on release).
    void Click(Vector2D p)
    {
        input.pointer.valid = true;
        input.pointer.x = p.x; input.pointer.y = p.y;
        haveInput = true;
        input.pointer.left = true;
        Frame();
        input.pointer.left = false;
        Frame();
        haveInput = false;
    }

    // One frame like the host application: Update then Draw (the debug layer manager calls DebugLayer().Draw).
    void Frame()
    {
        draw.requests.clear();
        view->Update(Ctx());
        view->DebugLayer().Draw(draw);
    }
};
} // namespace

// ---- AC 3 / config picks ----

TEST(HexWorldView, RegistersOnlyConfigListedFields)
{
    Rig r(R"({"fields":[{"id":"fake.height"}]})");
    EXPECT_EQ(r.registry.LayerCount(), 1u);
    EXPECT_NE(r.registry.Find(Dia::Core::StringCRC("fake.height")), nullptr);
    EXPECT_EQ(r.registry.Find(Dia::Core::StringCRC("fake.biome")), nullptr);   // offered by the sim, not in the config
    EXPECT_EQ(r.view->LayerCount(), 1u);
}

TEST(HexWorldView, LayersAreRegisteredAgainstOneGridInConfigOrder)
{
    Rig r(R"({"fields":[{"id":"fake.biome"},{"id":"fake.height"}]})");
    ASSERT_EQ(r.registry.LayerCount(), 2u);
    ASSERT_EQ(r.registry.GridCount(), 1u);
    EXPECT_EQ(r.registry.GridAt(0), &r.view->Grid().Desc());
    std::vector<std::string> ids;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l) { ids.push_back(l.id); });
    ASSERT_EQ(ids.size(), 2u);
    EXPECT_EQ(ids[0], "fake.biome");
    EXPECT_EQ(ids[1], "fake.height");
    const auto* biome = r.registry.Find(Dia::Core::StringCRC("fake.biome"));
    ASSERT_NE(biome, nullptr);
    EXPECT_EQ(biome->kind, Dia::CellLayers::CellValueKind::Category);
}

TEST(HexWorldView, AbsentSystemIsAbsent)
{
    // The config names a weather field, but no weather sim is loaded: unknown id, the rest builds, nothing named weather anywhere.
    Rig r(R"({"fields":[{"id":"fake.height"},{"id":"weather.rain"}]})");
    EXPECT_EQ(r.registry.LayerCount(), 1u);
    EXPECT_EQ(r.registry.Find(Dia::Core::StringCRC("weather.rain")), nullptr);
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l) { EXPECT_STRNE(l.id, "weather.rain"); });
}

TEST(HexWorldView, BuildFailsAndRegistersNothingWithNoLayers)
{
    Rig r(R"({"fields":[]})", nullptr, false);
    EXPECT_FALSE(r.view->Build());
    EXPECT_FALSE(r.view->IsBuilt());
    EXPECT_EQ(r.registry.LayerCount(), 0u);
    EXPECT_EQ(r.registrar.Count(), 0u);
}

TEST(HexWorldView, ViewerAndDebugLayerAreExposedNotRegistered)
{
    Rig r;
    ASSERT_NE(r.view->Viewer(), nullptr);
    EXPECT_EQ(r.view->DebugLayer().GetLayerName(), Dia::Core::StringCRC("hexworld.view"));
    // The only thing the view registers outside the layer registry is the sim-hosted cells.* commands.
    for (const std::string& name : r.registrar.Names()) { EXPECT_EQ(name.rfind("cells.", 0), 0u) << name; }
    EXPECT_TRUE(r.registrar.Has("cells.select.cell"));
    EXPECT_EQ(r.registry.OverlayCount(), 0u);   // none added
}

// ---- AC 5: version-gated redraw ----

TEST(HexWorldView, FirstDrawUploadsTheDefaultLayerOnce)
{
    Rig r;
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");
    r.Frame();
    EXPECT_EQ(r.view->UploadCount(), 1u);
    EXPECT_EQ(r.sim.ReadCount(0), 1u);
    EXPECT_EQ(r.sim.ReadCount(1), 0u);   // the inactive layer is never read
}

TEST(HexWorldView, UnchangedRevisionUploadsNothing)
{
    Rig r;
    r.Frame();
    const uint32_t uploads = r.view->UploadCount();
    for (int i = 0; i < 5; ++i) { r.Frame(); }
    EXPECT_EQ(r.view->UploadCount(), uploads);
    EXPECT_EQ(r.sim.ReadCount(0), 1u);
}

TEST(HexWorldView, VersionBumpReUploadsWithinAFramePair)
{
    Rig r;
    r.Frame();
    const uint32_t before = r.view->UploadCount();
    r.sim.SetRevision(5);
    r.Frame();
    r.Frame();
    EXPECT_EQ(r.view->UploadCount(), before + 1);
    EXPECT_EQ(r.sim.ReadCount(0), 2u);
}

TEST(HexWorldView, LayerSwitchUploadsOnce)
{
    Rig r;
    r.Frame();
    const uint32_t before = r.view->UploadCount();
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.biome");
    r.Frame();
    r.Frame();
    r.Frame();
    EXPECT_EQ(r.view->UploadCount(), before + 1);
    EXPECT_EQ(r.sim.ReadCount(1), 1u);
}

TEST(HexWorldView, SetLayerUnknownIdIsRefusedAndChangesNothing)
{
    Rig r;
    EXPECT_FALSE(r.view->SetLayer("weather.rain"));
    EXPECT_FALSE(r.view->SetLayer(nullptr));
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");
}

// ---- AC 10: rebuild ----

TEST(HexWorldView, SizeChangeRebuildsGridInPlaceAndReRegistersLayers)
{
    Rig r;
    r.Frame();
    const Dia::Graphics::CellGridDesc* descBefore = &r.view->Grid().Desc();
    const Dia::Graphics::CellGridDesc* registryGrid = r.registry.GridAt(0);
    ASSERT_EQ(registryGrid, descBefore);
    const uint64_t destroysBefore = r.cellField.GetStats().destroys;

    r.sim.SetDimensions({ 10, 7 });
    r.Frame();

    EXPECT_EQ(&r.view->Grid().Desc(), descBefore);             // stable address
    EXPECT_EQ(r.view->Grid().Dimensions().width, 10);
    EXPECT_EQ(r.view->Grid().Dimensions().height, 7);
    EXPECT_EQ(r.registry.LayerCount(), 2u);                    // layers re-registered
    ASSERT_EQ(r.registry.GridCount(), 1u);
    EXPECT_EQ(r.registry.GridAt(0), descBefore);
    const auto* l = r.registry.Find(Dia::Core::StringCRC("fake.height"));
    ASSERT_NE(l, nullptr);
    EXPECT_EQ(l->grid, descBefore);
    EXPECT_GT(r.cellField.GetStats().destroys, destroysBefore);   // the flush update released the old-size field layer
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");
}

TEST(HexWorldView, SizeChangeKeepsTheActiveLayerAndUploadsTheNewSize)
{
    Rig r;
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    const uint32_t before = r.view->UploadCount();
    r.sim.SetDimensions({ 12, 9 });
    r.Frame();
    r.Frame();
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.biome");
    EXPECT_EQ(r.view->UploadCount(), before + 1);
}

TEST(HexWorldView, SharedGridRebuildKeepsTheSharedAddress)
{
    SharedWorldHexGrid shared;
    Rig r(kBothFields, &shared);
    r.Frame();
    const WorldHexGrid* before = shared.Get();
    ASSERT_NE(before, nullptr);
    EXPECT_TRUE(shared.IsDriven());
    r.sim.SetDimensions({ 9, 9 });
    r.Frame();
    EXPECT_EQ(shared.Get(), before);
    EXPECT_EQ(shared->Dimensions().width, 9);
    r.view.reset();
    EXPECT_FALSE(shared.IsDriven());   // the owner resumes keeping the grid in step
}

// ---- AC 11: teardown ----

TEST(HexWorldView, TeardownIsIdempotentAndLeavesNothing)
{
    Rig r;
    r.Frame();
    r.view->Teardown();
    r.view->Teardown();
    EXPECT_FALSE(r.view->IsBuilt());
    EXPECT_EQ(r.view->Viewer(), nullptr);
    EXPECT_EQ(r.registry.LayerCount(), 0u);
    EXPECT_EQ(r.registrar.Count(), 0u);
    EXPECT_EQ(r.cellField.GetStats().creates, r.cellField.GetStats().destroys);
    r.Frame();   // a torn-down view ignores Update and Draw
    EXPECT_EQ(r.registry.LayerCount(), 0u);
}

TEST(HexWorldView, SecondBuildAfterTeardownLeaksNothing)
{
    Rig r;
    r.Frame();
    r.view->Teardown();
    ASSERT_TRUE(r.view->Build());
    r.Frame();
    EXPECT_EQ(r.registry.LayerCount(), 2u);
    EXPECT_EQ(r.registry.GridCount(), 1u);
    const size_t commands = r.registrar.Count();
    EXPECT_GT(commands, 0u);
    r.view->Teardown();
    EXPECT_EQ(r.registry.LayerCount(), 0u);
    EXPECT_EQ(r.registrar.Count(), 0u);
    EXPECT_EQ(r.cellField.GetStats().creates, r.cellField.GetStats().destroys);
    ASSERT_TRUE(r.view->Build());   // third visit: same registrations as the first
    EXPECT_EQ(r.registry.LayerCount(), 2u);
    EXPECT_EQ(r.registrar.Count(), commands);
}

TEST(HexWorldView, DestructorTearsDown)
{
    Rig r;
    r.Frame();
    r.view.reset();
    EXPECT_EQ(r.registry.LayerCount(), 0u);
    EXPECT_EQ(r.registrar.Count(), 0u);
}

TEST(HexWorldView, TeardownRestoresTheCamera)
{
    Rig r;
    r.camX = 3.0f; r.camY = 4.0f; r.camZoom = 2.0f;
    r.Frame();
    EXPECT_NE(r.camZoom, 2.0f);   // the view fitted its own camera
    r.view->Teardown();
    EXPECT_FLOAT_EQ(r.camX, 3.0f);
    EXPECT_FLOAT_EQ(r.camY, 4.0f);
    EXPECT_FLOAT_EQ(r.camZoom, 2.0f);
}

// ---- Not ready: greyed, fallback, no switch back ----

TEST(HexWorldView, NotReadyLayersStayListedDisabledWithReason)
{
    Rig r;
    r.sim.SetAvailability(false, "fake spinning up");
    uint32_t seen = 0;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l)
    {
        ++seen;
        EXPECT_FALSE(l.enabled) << l.id;
        EXPECT_STREQ(l.reason, "fake spinning up");
    });
    EXPECT_EQ(seen, 2u);
    EXPECT_EQ(r.registry.LayerCount(), 2u);   // still registered, just disabled
    EXPECT_FALSE(r.view->SetLayer("fake.biome"));
}

TEST(HexWorldView, ActiveLayerUnavailableFallsBackToDefaultAndDoesNotSwitchBack)
{
    Rig r;
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    r.sim.SetAvailability(false, "reloading");
    r.Frame();
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");
    EXPECT_EQ(r.view->FallbackCount(), 1u);
    r.Frame();
    r.Frame();
    EXPECT_EQ(r.view->FallbackCount(), 1u);   // one fallback, not one per frame

    r.sim.SetAvailability(true, "");
    r.Frame();
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");   // ready again re-enables, never moves the active layer
    uint32_t enabled = 0;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l) { enabled += l.enabled ? 1u : 0u; });
    EXPECT_EQ(enabled, 2u);
}

TEST(HexWorldView, HotkeysAreInertWhileNotReady)
{
    Rig r;
    r.sim.SetAvailability(false, "weather Failing");
    EXPECT_FALSE(r.view->OnHotkey("b"));
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");
    r.sim.SetAvailability(true, "");
    EXPECT_TRUE(r.view->OnHotkey("B"));   // case-insensitive
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.biome");
    EXPECT_FALSE(r.view->OnHotkey("z"));
    EXPECT_FALSE(r.view->OnHotkey(""));
}

// ---- Camera and input through ports ----

TEST(HexWorldView, UpdateFitsTheCameraAndPublishesItThroughThePort)
{
    Rig r;
    r.Frame();
    EXPECT_GT(r.setCameraCalls, 0u);
    EXPECT_GT(r.camZoom, 0.0f);
    EXPECT_FLOAT_EQ(r.camZoom, r.view->Camera().State().zoom);
}

TEST(HexWorldView, KeyboardPanMovesTheCamera)
{
    Rig r;
    r.Frame();
    const float x0 = r.view->Camera().State().centreX;
    r.input.pointer.valid = true;
    r.input.camera.keyD = true;
    r.haveInput = true;
    r.Frame();
    r.Frame();
    EXPECT_GT(r.view->Camera().State().centreX, x0);
}

// ---- AC 14: threading ----

TEST(HexWorldView, OwnerThreadIsTheConstructingThread)
{
    Rig r;
    EXPECT_TRUE(r.view->IsOwnerThread());
    bool onOther = true;
    std::thread t([&]() { onOther = r.view->IsOwnerThread(); });
    t.join();
    EXPECT_FALSE(onOther);
}

TEST(HexWorldView, ViewBuiltOnAnotherThreadIsOwnedByThatThread)
{
    bool ownedByWorker = false;
    bool ownedByMain = true;
    std::thread t([&]()
    {
        Rig r;   // constructed (and destroyed) on the worker thread
        ownedByWorker = r.view->IsOwnerThread();
    });
    t.join();
    Rig mainRig;
    ownedByMain = mainRig.view->IsOwnerThread();
    EXPECT_TRUE(ownedByWorker);
    EXPECT_TRUE(ownedByMain);
}

// ---- Selection (AC 8) ----

TEST(HexWorldViewSelection, SelectCellOutOfBoundsIsRejected)
{
    Rig r;
    EXPECT_FALSE(r.view->SelectCell(-1, 0));
    EXPECT_FALSE(r.view->SelectCell(0, -1));
    EXPECT_FALSE(r.view->SelectCell(8, 0));
    EXPECT_FALSE(r.view->SelectCell(0, 6));
    EXPECT_FALSE(r.view->HasSelection());
}

TEST(HexWorldViewSelection, SelectCellThenClear)
{
    Rig r;
    EXPECT_TRUE(r.view->SelectCell(3, 2));
    int x = -1, y = -1;
    ASSERT_TRUE(r.view->GetSelection(x, y));
    EXPECT_EQ(x, 3);
    EXPECT_EQ(y, 2);
    r.view->ClearSelection();
    EXPECT_FALSE(r.view->HasSelection());
}

TEST(HexWorldViewSelection, SelectBeforeBuildIsRejected)
{
    Rig r(kBothFields, nullptr, false);
    EXPECT_FALSE(r.view->SelectCell(1, 1));
}

TEST(HexWorldViewSelection, ClickSelectsExactlyOneCell)
{
    Rig r;
    r.Frame();   // fits the camera
    r.Click(r.PixelOf(4, 3));
    int x = -1, y = -1;
    ASSERT_TRUE(r.view->GetSelection(x, y));
    EXPECT_EQ(x, 4);
    EXPECT_EQ(y, 3);
    const Dia::CellLayers::ICellSelectionView* sel = r.registry.SelectionView(&r.view->Grid().Desc());
    ASSERT_NE(sel, nullptr);
    EXPECT_EQ(sel->Count(), 1u);
    r.Click(r.PixelOf(1, 1));   // a second click replaces, not adds
    EXPECT_EQ(sel->Count(), 1u);
    ASSERT_TRUE(r.view->GetSelection(x, y));
    EXPECT_EQ(x, 1);
    EXPECT_EQ(y, 1);
}

TEST(HexWorldViewSelection, OffMapClickClearsTheSelection)
{
    Rig r;
    r.Frame();
    ASSERT_TRUE(r.view->SelectCell(2, 2));
    r.Click(Vector2D(1.0f, 1.0f));   // top-left corner of the window: outside the fitted map
    EXPECT_FALSE(r.view->HasSelection());
}

TEST(HexWorldViewSelection, DetailProviderIsInvokedForTheSelectedCellAndActiveSystemIsFirst)
{
    Rig r;
    struct Extra
    {
        uint32_t cell = 0xFFFFFFFFu;
        void Build(uint32_t c, Dia::CellLayers::CellDetailBuilder& out) { cell = c; out.Row("Extra", "yes"); }
    } extra;
    ASSERT_TRUE(r.view->AddDetailProvider("GameContent", fastdelegate::MakeDelegate(&extra, &Extra::Build)));
    EXPECT_FALSE(r.view->AddDetailProvider("GameContent", fastdelegate::MakeDelegate(&extra, &Extra::Build)));   // duplicate name
    ASSERT_TRUE(r.view->SelectCell(3, 2));

    Dia::CellLayers::CellDetailResult result;
    const uint32_t called = r.registry.Details().Build(&r.view->Grid().Desc(), 2u * 8u + 3u, nullptr, result);
    EXPECT_EQ(called, 2u);   // the offering system ("Fake") and the extra
    EXPECT_EQ(extra.cell, 19u);
    ASSERT_GE(result.Count(), 5u);
    EXPECT_EQ(result.At(0).kind, Dia::CellLayers::CellDetailRowKind::Section);
    EXPECT_TRUE(result.At(0).label == "Fake");   // the system's rows come first, in the HexWorld Viewer
    bool sawHeight = false;
    for (uint32_t i = 0; i < result.Count(); ++i)
    {
        if (result.At(i).kind == Dia::CellLayers::CellDetailRowKind::Text && result.At(i).text == "19") { sawHeight = true; }
    }
    EXPECT_TRUE(sawHeight);   // fake.height at cell 19 reads 19
}

TEST(HexWorldViewSelection, ProviderCountsAreRemovedByTeardownAndRestoredByRebuild)
{
    Rig r;
    EXPECT_EQ(r.registry.Details().ProviderCount(), 1u);
    r.view->Teardown();
    EXPECT_EQ(r.registry.Details().ProviderCount(), 0u);
    ASSERT_TRUE(r.view->Build());
    EXPECT_EQ(r.registry.Details().ProviderCount(), 1u);
}

// ---- Overlays (AC 9) ----

namespace
{
struct DroppingDraw : public FakeDebugDraw
{
    uint32_t dropped = 0;
    uint32_t DroppedCount() const override { return dropped; }
};
}

TEST(HexWorldViewOverlay, DrawsOnlyWhenEnabledAndAvailable)
{
    Rig r;
    FakeHexWorldOverlay o("fake.overlay", "Fake overlay", false, true);
    ASSERT_TRUE(r.view->AddOverlay(&o));
    r.Frame();
    EXPECT_EQ(o.DrawCount(), 0u);   // default off
    ASSERT_TRUE(r.view->SetOverlayEnabled("fake.overlay", true));
    r.Frame();
    EXPECT_EQ(o.DrawCount(), 1u);
    ASSERT_TRUE(r.view->SetOverlayEnabled("fake.overlay", false));
    r.Frame();
    EXPECT_EQ(o.DrawCount(), 1u);
}

TEST(HexWorldViewOverlay, UnavailableOverlayIsNotDrawnEvenWhenEnabled)
{
    Rig r;
    FakeHexWorldOverlay o("fake.overlay", "Fake overlay", true, false);
    ASSERT_TRUE(r.view->AddOverlay(&o));
    r.Frame();
    EXPECT_EQ(o.DrawCount(), 0u);
    o.SetAvailable(true);
    r.Frame();
    EXPECT_EQ(o.DrawCount(), 1u);
}

TEST(HexWorldViewOverlay, DefaultEnabledStateIsRespectedAndListed)
{
    Rig r;
    FakeHexWorldOverlay on("a.on", "On", true, true);
    FakeHexWorldOverlay off("b.off", "Off", false, true);
    ASSERT_TRUE(r.view->AddOverlay(&on));
    ASSERT_TRUE(r.view->AddOverlay(&off));
    EXPECT_FALSE(r.view->AddOverlay(&on));   // same id twice
    EXPECT_FALSE(r.view->AddOverlay(nullptr));
    std::vector<std::string> rows;
    r.view->ListOverlays([&](const HexWorldView::OverlayInfo& i)
    {
        rows.push_back(std::string(i.id) + ":" + i.label + ":" + (i.enabled ? "1" : "0") + (i.available ? "1" : "0"));
    });
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0], "a.on:On:11");
    EXPECT_EQ(rows[1], "b.off:Off:01");
    EXPECT_FALSE(r.view->SetOverlayEnabled("missing", true));
    r.Frame();
    EXPECT_EQ(on.DrawCount(), 1u);
    EXPECT_EQ(off.DrawCount(), 0u);
}

TEST(HexWorldViewOverlay, OverlayReceivesTheCurrentSelection)
{
    Rig r;
    FakeHexWorldOverlay o("fake.overlay", "Fake overlay", true, true);
    ASSERT_TRUE(r.view->AddOverlay(&o));
    r.Frame();
    EXPECT_FALSE(o.LastSelection().hasSelection);
    ASSERT_TRUE(r.view->SelectCell(3, 2));
    r.Frame();
    EXPECT_TRUE(o.LastSelection().hasSelection);
    EXPECT_EQ(o.LastSelection().cellIndex, 19u);
}

TEST(HexWorldViewOverlay, DroppedLineCountIsSurfaced)
{
    Rig r;
    DroppingDraw d;
    d.dropped = 7;
    EXPECT_EQ(r.view->DroppedLineCount(), 0u);
    r.view->Update(Ctx());
    r.view->DebugLayer().Draw(d);
    EXPECT_EQ(r.view->DroppedLineCount(), 7u);
}

TEST(HexWorldViewOverlay, AlphaComesFromTheConfigTweakable)
{
    Rig absent;
    EXPECT_FALSE(absent.view->OverlayAlpha().present);
    Rig r(R"({"fields":[{"id":"fake.height"}],"tweakables":{"overlay_alpha":0.35}})");
    ASSERT_TRUE(r.view->OverlayAlpha().present);
    EXPECT_FLOAT_EQ(r.view->OverlayAlpha().value, 0.35f);
}

namespace
{
const char* kLookConfig = R"({"fields":[{"id":"fake.height"},{"id":"fake.biome","hotkey":"b"}],"terrain_shade":true,
    "tweakables":{"transition_ms":{"value":200,"min":0,"max":1500},"shade_strength":{"value":0.35,"min":0,"max":1},
                  "overlay_alpha":{"value":0.85,"min":0.2,"max":1}}})";

struct Look { std::string id, label; bool isBool; float value; bool hasRange; float min, max; bool enabled; };

std::vector<Look> Looks(const HexWorldView& v)
{
    std::vector<Look> out;
    v.ListLooks([&](const HexWorldView::LookInfo& l) { out.push_back({ l.id, l.label, l.isBool, l.value, l.hasRange, l.min, l.max, l.enabled }); });
    return out;
}

const Look* FindLook(const std::vector<Look>& all, const char* id)
{
    for (const Look& l : all) { if (l.id == id) { return &l; } }
    return nullptr;
}

// Draws one line of a known alpha so the overlay alpha look can be measured at the sink.
class LineOverlay : public IHexWorldOverlay
{
public:
    const char* Id() const override { return "fake.line"; }
    const char* Label() const override { return "Line"; }
    bool DefaultEnabled() const override { return true; }
    bool Available() const override { return true; }
    void Draw(Dia::Core::IDebugDraw& draw, const OverlaySelection&) override
    {
        draw.RequestDraw(Vector2D(0.0f, 0.0f), Vector2D(1.0f, 1.0f), Dia::Core::RGBA(10, 20, 30, 200));
    }
};
} // namespace

TEST(HexWorldViewLook, ListsTheFourLooksWithSidecarRangesAndLabels)
{
    Rig r(kLookConfig);
    const std::vector<Look> looks = Looks(*r.view);
    ASSERT_EQ(looks.size(), 4u);
    const Look* blend = FindLook(looks, "transition_ms");
    const Look* under = FindLook(looks, "terrain_shade");
    const Look* mix   = FindLook(looks, "shade_strength");
    const Look* alpha = FindLook(looks, "overlay_alpha");
    ASSERT_TRUE(blend && under && mix && alpha);
    EXPECT_EQ(blend->label, "Week blend");
    EXPECT_EQ(under->label, "Terrain under layer");
    EXPECT_EQ(mix->label, "Terrain mix");
    EXPECT_EQ(alpha->label, "Overlay alpha");
    EXPECT_TRUE(blend->hasRange); EXPECT_FLOAT_EQ(blend->min, 0.0f); EXPECT_FLOAT_EQ(blend->max, 1500.0f); EXPECT_FLOAT_EQ(blend->value, 200.0f);
    EXPECT_TRUE(mix->hasRange);   EXPECT_FLOAT_EQ(mix->max, 1.0f);   EXPECT_FLOAT_EQ(mix->value, 0.35f);
    EXPECT_TRUE(alpha->hasRange); EXPECT_FLOAT_EQ(alpha->min, 0.2f); EXPECT_FLOAT_EQ(alpha->value, 0.85f);
    EXPECT_TRUE(under->isBool);   EXPECT_FLOAT_EQ(under->value, 1.0f); EXPECT_FALSE(under->hasRange);
    EXPECT_FALSE(blend->isBool || mix->isBool || alpha->isBool);
}

TEST(HexWorldViewLook, SetLookClampsToTheSidecarRangeAndRoundTrips)
{
    Rig r(kLookConfig);
    EXPECT_TRUE(r.view->SetLook("transition_ms", 99999.0f));
    EXPECT_FLOAT_EQ(r.view->TransitionMs(), 1500.0f);
    EXPECT_TRUE(r.view->SetLook("transition_ms", 400.0f));
    EXPECT_FLOAT_EQ(FindLook(Looks(*r.view), "transition_ms")->value, 400.0f);
    EXPECT_TRUE(r.view->SetLook("shade_strength", 5.0f));
    EXPECT_FLOAT_EQ(r.view->ShadeStrength(), 1.0f);
    EXPECT_TRUE(r.view->SetLook("overlay_alpha", 0.0f));
    EXPECT_FLOAT_EQ(r.view->OverlayAlphaValue(), 0.2f);
    EXPECT_FLOAT_EQ(FindLook(Looks(*r.view), "overlay_alpha")->value, 0.2f);
}

TEST(HexWorldViewLook, BoolLookTakesAnyValueAtOrAboveHalf)
{
    Rig r(kLookConfig);
    EXPECT_TRUE(r.view->TerrainShade());
    EXPECT_TRUE(r.view->SetLook("terrain_shade", 0.0f));
    EXPECT_FALSE(r.view->TerrainShade());
    EXPECT_FLOAT_EQ(FindLook(Looks(*r.view), "terrain_shade")->value, 0.0f);
    EXPECT_TRUE(r.view->SetLook("terrain_shade", 1.0f));
    EXPECT_TRUE(r.view->TerrainShade());
}

TEST(HexWorldViewLook, UnknownIdIsRefusedAndNanIsHarmless)
{
    Rig r(kLookConfig);
    EXPECT_FALSE(r.view->SetLook("nope", 1.0f));
    EXPECT_FALSE(r.view->SetLook(nullptr, 1.0f));
    EXPECT_FALSE(r.view->SetLook("", 1.0f));
    EXPECT_TRUE(r.view->SetLook("overlay_alpha", std::numeric_limits<float>::quiet_NaN()));
    const float a = r.view->OverlayAlphaValue();
    EXPECT_TRUE(a >= 0.2f && a <= 1.0f);
}

TEST(HexWorldViewLook, TerrainMixIsDisabledWhileTerrainUnderLayerIsOff)
{
    Rig r(kLookConfig);
    EXPECT_TRUE(FindLook(Looks(*r.view), "shade_strength")->enabled);
    r.view->SetLook("terrain_shade", 0.0f);
    EXPECT_FALSE(FindLook(Looks(*r.view), "shade_strength")->enabled);
    EXPECT_TRUE(FindLook(Looks(*r.view), "transition_ms")->enabled);
}

TEST(HexWorldViewLook, WithoutASidecarOrConfigRangeTheLookReportsNoRange)
{
    Rig r;   // no tweakables
    const std::vector<Look> looks = Looks(*r.view);
    ASSERT_EQ(looks.size(), 4u);
    EXPECT_FALSE(FindLook(looks, "transition_ms")->hasRange);
    EXPECT_FLOAT_EQ(FindLook(looks, "overlay_alpha")->value, 1.0f);   // identity: overlays draw unchanged
}

TEST(HexWorldViewLook, OverlayAlphaScalesOverlayLinesAtTheSink)
{
    Rig r(kLookConfig);
    LineOverlay o;
    ASSERT_TRUE(r.view->AddOverlay(&o));
    r.view->SetLook("overlay_alpha", 1.0f);
    r.Frame();
    ASSERT_FALSE(r.draw.lines.empty());
    EXPECT_EQ(r.draw.lines.back().colour.A(), 200);
    r.draw.lines.clear();
    r.view->SetLook("overlay_alpha", 0.5f);
    r.Frame();
    ASSERT_FALSE(r.draw.lines.empty());
    EXPECT_EQ(r.draw.lines.back().colour.A(), 100);
    EXPECT_EQ(r.draw.lines.back().colour.R(), 10);   // only alpha changes
}

TEST(HexWorldViewOverlay, TeardownRemovesRegistrationsAndRebuildRestoresThem)
{
    Rig r;
    FakeHexWorldOverlay o("fake.overlay", "Fake overlay", true, true);
    ASSERT_TRUE(r.view->AddOverlay(&o));
    EXPECT_EQ(r.registry.OverlayCount(), 1u);
    r.view->Teardown();
    r.view->Teardown();
    EXPECT_EQ(r.registry.OverlayCount(), 0u);
    EXPECT_EQ(r.registry.Details().ProviderCount(), 0u);
    ASSERT_TRUE(r.view->Build());
    EXPECT_EQ(r.registry.OverlayCount(), 1u);
    r.Frame();
    EXPECT_EQ(o.DrawCount(), 1u);   // default-enabled again after the rebuild
    r.view.reset();
    EXPECT_EQ(r.registry.OverlayCount(), 0u);
}

// ---- AC 6: week transition ----

namespace
{
std::vector<float> Opacities(const HexWorldView& v)
{
    std::vector<float> out;
    for (const HexWorldView::DrawnLayer& l : v.LastDrawn()) { out.push_back(l.opacity); }
    return out;
}
// Frame with a fresh committed version of the active layer.
void Bump(Rig& r, uint64_t revision) { r.sim.SetRevision(revision); r.Frame(); }
} // namespace

TEST(HexWorldViewTransition, ZeroTransitionShowsTheNewValuesOnTheNextDraw)
{
    Rig r;
    EXPECT_FLOAT_EQ(r.view->TransitionMs(), 0.0f);
    r.Frame();
    Bump(r, 2);
    EXPECT_EQ(r.view->UploadCount(), 2u);
    EXPECT_FALSE(r.view->IsTransitioning());
    ASSERT_EQ(r.view->LastDrawn().size(), 1u);
    EXPECT_EQ(r.view->LastDrawn()[0].role, HexWorldView::DrawnLayer::Role::Active);
    EXPECT_FLOAT_EQ(r.view->LastDrawn()[0].opacity, 1.0f);
    ASSERT_EQ(r.draw.requests.size(), 1u);
    EXPECT_FLOAT_EQ(r.draw.requests[0].opacity, 1.0f);
    EXPECT_EQ(r.view->HeldUploadCount(), 1u);
}

TEST(HexWorldViewTransition, NonZeroRampsMonotonicallyAndLandsOnTheExactValues)
{
    Rig r;
    r.view->SetTransitionMs(100.0f);
    r.Frame();                                   // first upload: nothing to fade from
    ASSERT_EQ(r.draw.requests.size(), 1u);
    const Dia::Core::CellFieldLayerHandle newLayer = r.draw.requests[0].layer;

    Bump(r, 2);                                  // t = 0
    ASSERT_TRUE(r.view->IsTransitioning());
    EXPECT_EQ(r.view->HeldUploadCount(), 2u);    // exactly two uploads during the fade
    ASSERT_EQ(r.draw.requests.size(), 2u);
    EXPECT_EQ(r.view->LastDrawn()[0].role, HexWorldView::DrawnLayer::Role::Previous);
    EXPECT_FLOAT_EQ(r.view->LastDrawn()[0].opacity, 1.0f);
    EXPECT_FLOAT_EQ(r.view->LastDrawn()[1].opacity, 0.0f);
    EXPECT_NE(r.draw.requests[0].layer.index, r.draw.requests[1].layer.index);   // previous and new are different layers
    EXPECT_EQ(r.draw.requests[1].layer.index, newLayer.index);

    float last = 0.0f;
    for (double t : { 25.0, 50.0, 75.0 })
    {
        r.nowMs = t;
        r.Frame();
        ASSERT_TRUE(r.view->IsTransitioning());
        const float a = Opacities(*r.view).back();
        EXPECT_GT(a, last);
        EXPECT_LT(a, 1.0f);
        EXPECT_FLOAT_EQ(a, static_cast<float>(t / 100.0));
        last = a;
    }
    r.nowMs = 100.0;
    r.Frame();
    EXPECT_FALSE(r.view->IsTransitioning());
    ASSERT_EQ(r.draw.requests.size(), 1u);       // the previous upload is gone
    EXPECT_FLOAT_EQ(r.draw.requests[0].opacity, 1.0f);
    EXPECT_EQ(r.draw.requests[0].layer.index, newLayer.index);
    EXPECT_EQ(r.view->HeldUploadCount(), 1u);
}

TEST(HexWorldViewTransition, PausingDuringAFadeCompletesItAndPausedBumpsSnap)
{
    Rig r;
    r.view->SetTransitionMs(100.0f);
    r.Frame();
    Bump(r, 2);
    r.nowMs = 30.0;
    r.Frame();
    ASSERT_TRUE(r.view->IsTransitioning());

    r.view->SetClockPaused(true);                // the clock-pause signal
    EXPECT_FALSE(r.view->IsTransitioning());
    r.Frame();
    EXPECT_EQ(Opacities(*r.view), std::vector<float>({ 1.0f }));

    Bump(r, 3);                                  // a stepped commit while paused lands exactly, no fade
    EXPECT_FALSE(r.view->IsTransitioning());
    EXPECT_EQ(Opacities(*r.view), std::vector<float>({ 1.0f }));

    r.view->SetClockPaused(false);
    Bump(r, 4);                                  // running again: fades
    EXPECT_TRUE(r.view->IsTransitioning());
    r.view->CompleteTransition();                // the explicit form
    r.Frame();
    EXPECT_EQ(Opacities(*r.view), std::vector<float>({ 1.0f }));
}

TEST(HexWorldViewTransition, LayerSwitchSnapsWithoutFading)
{
    Rig r;
    r.view->SetTransitionMs(100.0f);
    r.Frame();
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    EXPECT_FALSE(r.view->IsTransitioning());
    EXPECT_EQ(Opacities(*r.view), std::vector<float>({ 1.0f }));
}

TEST(HexWorldViewTransition, SizeChangeMidFadeClearsTheFade)
{
    Rig r;
    r.view->SetTransitionMs(100.0f);
    r.Frame();
    Bump(r, 2);
    ASSERT_TRUE(r.view->IsTransitioning());
    r.sim.SetDimensions({ 10, 7 });
    r.nowMs = 10.0;
    r.Frame();
    EXPECT_FALSE(r.view->IsTransitioning());
    EXPECT_EQ(r.view->HeldUploadCount(), 1u);
    EXPECT_EQ(Opacities(*r.view), std::vector<float>({ 1.0f }));
    Bump(r, 3);                                  // and the next version fades again at the new size
    EXPECT_TRUE(r.view->IsTransitioning());
}

TEST(HexWorldViewTransition, TeardownDuringAFadeLeaksNothing)
{
    Rig r;
    r.view->SetTransitionMs(100.0f);
    r.Frame();
    Bump(r, 2);
    ASSERT_TRUE(r.view->IsTransitioning());
    r.view->Teardown();
    EXPECT_FALSE(r.view->IsTransitioning());
    EXPECT_EQ(r.view->HeldUploadCount(), 0u);
    EXPECT_EQ(r.cellField.GetStats().creates, r.cellField.GetStats().destroys);
    r.Frame();                                   // torn down: ignored
}

TEST(HexWorldViewTransition, TransitionMsIsClampedAndTweakableLive)
{
    Rig r;
    r.view->SetTransitionMs(-5.0f);
    EXPECT_FLOAT_EQ(r.view->TransitionMs(), 0.0f);
    r.view->SetTransitionMs(250.0f);
    EXPECT_FLOAT_EQ(r.view->TransitionMs(), 250.0f);
    r.Frame();
    Bump(r, 2);
    ASSERT_TRUE(r.view->IsTransitioning());
    r.view->SetTransitionMs(0.0f);               // live change to snap completes the fade
    EXPECT_FALSE(r.view->IsTransitioning());
}

// ---- AC 7: terrain shade ----

TEST(HexWorldViewShade, OffByDefaultAndDrawsOnlyTheActiveLayer)
{
    Rig r;
    EXPECT_FALSE(r.view->TerrainShade());
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    ASSERT_EQ(r.draw.requests.size(), 1u);
}

TEST(HexWorldViewShade, OnDrawsTheDefaultLayerSecondAtShadeStrength)
{
    Rig r;
    r.view->SetTerrainShade(true);
    r.view->SetShadeStrength(0.35f);
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    ASSERT_EQ(r.draw.requests.size(), 2u);
    ASSERT_EQ(r.view->LastDrawn().size(), 2u);
    EXPECT_EQ(r.view->LastDrawn()[0].role, HexWorldView::DrawnLayer::Role::Active);
    EXPECT_FLOAT_EQ(r.draw.requests[0].opacity, 1.0f);
    EXPECT_EQ(r.view->LastDrawn()[1].role, HexWorldView::DrawnLayer::Role::Shade);
    EXPECT_FLOAT_EQ(r.draw.requests[1].opacity, 0.35f);
    EXPECT_NE(r.draw.requests[0].layer.index, r.draw.requests[1].layer.index);
}

TEST(HexWorldViewShade, TurningItOffRemovesTheLayerCleanly)
{
    Rig r;
    r.view->SetTerrainShade(true);
    r.view->SetShadeStrength(0.5f);
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    ASSERT_EQ(r.draw.requests.size(), 2u);
    const uint64_t destroysBefore = r.cellField.GetStats().destroys;
    r.view->SetTerrainShade(false);
    r.Frame();
    EXPECT_EQ(r.draw.requests.size(), 1u);
    EXPECT_GT(r.cellField.GetStats().destroys, destroysBefore);   // the shade layer was released, not just hidden
    r.view->Teardown();
    EXPECT_EQ(r.cellField.GetStats().creates, r.cellField.GetStats().destroys);
}

TEST(HexWorldViewShade, NotAppliedWhenTheActiveLayerIsTheDefaultLayer)
{
    Rig r;
    r.view->SetTerrainShade(true);
    r.view->SetShadeStrength(0.5f);
    r.Frame();                                   // active == default (fake.height)
    EXPECT_EQ(r.draw.requests.size(), 1u);
    EXPECT_EQ(r.view->LastDrawn().size(), 1u);
}

TEST(HexWorldViewShade, StrengthZeroIsDataOnlyAndTheWeekFadeNeverTouchesTerrain)
{
    Rig r;
    r.view->SetTerrainShade(true);
    r.view->SetShadeStrength(0.0f);
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    EXPECT_EQ(r.draw.requests.size(), 1u);       // 0 = data only

    r.view->SetShadeStrength(0.4f);
    r.view->SetTransitionMs(100.0f);
    r.Frame();
    Bump(r, 2);
    ASSERT_TRUE(r.view->IsTransitioning());
    // previous data, new data (ramping), terrain: the terrain opacity stays at shade_strength through the whole fade
    ASSERT_EQ(r.view->LastDrawn().size(), 3u);
    EXPECT_FLOAT_EQ(r.view->LastDrawn()[2].opacity, 0.4f);
    r.nowMs = 60.0;
    r.Frame();
    EXPECT_FLOAT_EQ(r.view->LastDrawn()[1].opacity, 0.6f);
    EXPECT_FLOAT_EQ(r.view->LastDrawn()[2].opacity, 0.4f);
}

TEST(HexWorldViewShade, ConfigCanTurnItOnAndStrengthIsClamped)
{
    Rig r(R"({"terrain_shade":true,"fields":[{"id":"fake.height"},{"id":"fake.biome","hotkey":"b"}]})");
    EXPECT_TRUE(r.view->TerrainShade());
    r.view->SetShadeStrength(7.0f);
    EXPECT_FLOAT_EQ(r.view->ShadeStrength(), 1.0f);
    r.view->SetShadeStrength(-1.0f);
    EXPECT_FLOAT_EQ(r.view->ShadeStrength(), 0.0f);
}

// ---- Instrumentation (task 8, AC 13): health reporter and metrics ----
#include <DiaObservation/Metric/MetricRegistry.h>

namespace
{
using Dia::Observation::Health::HealthStatus;
using Dia::Observation::Metric::MetricRegistry;

uint64_t CounterValue(const char* name)
{
    auto* c = MetricRegistry::Instance().FindCounter(Dia::Core::StringCRC(name));
    return c ? c->Value() : ~0ull;
}
double GaugeValue(const char* name)
{
    auto* g = MetricRegistry::Instance().FindGauge(Dia::Core::StringCRC(name));
    return g ? g->Value() : -1.0;
}

// Offer whose version callback skews Dimensions() once armed, so the size-mismatch guard in the read path trips mid-draw.
class SkewingOffer : public FakeHexWorldFieldOffer
{
public:
    using FakeHexWorldFieldOffer::FakeHexWorldFieldOffer;
    void Arm() { mArmed = true; }
    GridDimensions Dimensions() const override
    {
        GridDimensions d = FakeHexWorldFieldOffer::Dimensions();
        if (mSkewed) { d.width += 1; }
        return d;
    }
    FieldOffer OfferAt(uint32_t index) const override
    {
        FieldOffer f = FakeHexWorldFieldOffer::OfferAt(index);
        mInnerVersion = f.version;
        mInnerCtx = f.ctx;
        f.version = &SkewVersion;
        f.ctx = const_cast<SkewingOffer*>(this);
        return f;
    }
private:
    static uint64_t SkewVersion(void* ctx)
    {
        SkewingOffer* self = static_cast<SkewingOffer*>(ctx);
        if (self->mArmed) { self->mSkewed = true; }
        return self->mInnerVersion(self->mInnerCtx);
    }
    bool mArmed = false;
    bool mSkewed = false;
    mutable uint64_t (*mInnerVersion)(void*) = nullptr;
    mutable void* mInnerCtx = nullptr;
};
} // namespace

TEST(HexWorldViewHealth, NameIsStable)
{
    Rig r;
    EXPECT_EQ(r.view->GetReporterName(), Dia::Core::StringCRC("hexworld.view"));
}

TEST(HexWorldViewHealth, HealthyWhenBuiltAndShowingTheActiveLayer)
{
    Rig r;
    r.Frame();
    EXPECT_EQ(r.view->HealthState(), HealthStatus::kOK);
    EXPECT_EQ(r.view->Report().status, HealthStatus::kOK);
}

TEST(HexWorldViewHealth, FailingWhenConfigLeftNoLayers)
{
    Rig r(R"({"fields":[]})", nullptr, false);
    EXPECT_FALSE(r.view->Build());
    EXPECT_EQ(r.view->HealthState(), HealthStatus::kFailing);
    const auto h = r.view->Report();
    EXPECT_EQ(h.status, HealthStatus::kFailing);
    EXPECT_EQ(h.reason, Dia::Core::StringCRC("no_layers"));
}

TEST(HexWorldViewHealth, FailingWhenConfigNamesOnlyUnknownIds)
{
    Rig r(R"({"fields":[{"id":"nope.nothing"}]})", nullptr, false);
    EXPECT_EQ(r.view->HealthState(), HealthStatus::kFailing);
}

TEST(HexWorldViewHealth, DegradedAfterTheActiveLayerFallsBack)
{
    Rig r;
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    r.sim.SetAvailability(false, "reloading");
    r.Frame();
    ASSERT_EQ(r.view->FallbackCount(), 1u);
    const auto h = r.view->Report();
    EXPECT_EQ(h.status, HealthStatus::kDegraded);
    EXPECT_EQ(h.reason, Dia::Core::StringCRC("layer_unavailable"));
    EXPECT_EQ(h.warnings, 1u);
}

TEST(HexWorldViewHealth, DegradedWhenTheDefaultLayerItselfIsUnavailable)
{
    Rig r;
    r.Frame();
    r.sim.SetAvailability(false, "reloading");
    r.Frame();
    EXPECT_EQ(r.view->FallbackCount(), 0u);   // nothing to fall back to
    EXPECT_EQ(r.view->HealthState(), HealthStatus::kDegraded);
}

TEST(HexWorldViewHealth, HealthyAgainOnceTheLayerIsReadyAndSelected)
{
    Rig r;
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    r.sim.SetAvailability(false, "reloading");
    r.Frame();
    ASSERT_EQ(r.view->HealthState(), HealthStatus::kDegraded);
    r.sim.SetAvailability(true, "");
    r.Frame();
    EXPECT_EQ(r.view->HealthState(), HealthStatus::kDegraded);   // sticky: the view still shows the fallback
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    EXPECT_EQ(r.view->HealthState(), HealthStatus::kOK);
}

TEST(HexWorldViewHealth, TeardownAndRebuildClearDegraded)
{
    Rig r;
    r.sim.SetAvailability(false, "x");
    r.Frame();
    ASSERT_EQ(r.view->HealthState(), HealthStatus::kDegraded);
    r.view->Teardown();
    r.sim.SetAvailability(true, "");
    ASSERT_TRUE(r.view->Build());
    EXPECT_EQ(r.view->HealthState(), HealthStatus::kOK);
}

TEST(HexWorldViewMetrics, RegisterCreatesTheThreeNamedMetricsAtZero)
{
    Rig r;
    auto& reg = MetricRegistry::Instance();
    r.view->RegisterMetrics(reg);
    EXPECT_EQ(CounterValue("hexworld_view.upload_count"), 0u);
    EXPECT_EQ(CounterValue("hexworld_view.read_failures"), 0u);
    EXPECT_EQ(GaugeValue("hexworld_view.dropped_lines"), 0.0);
    r.view->UnregisterMetrics(reg);
}

TEST(HexWorldViewMetrics, UploadCountFollowsUploadFrames)
{
    Rig r;
    auto& reg = MetricRegistry::Instance();
    r.view->RegisterMetrics(reg);
    r.Frame();
    EXPECT_EQ(CounterValue("hexworld_view.upload_count"), 1u);
    r.Frame();
    EXPECT_EQ(CounterValue("hexworld_view.upload_count"), 1u);   // unchanged revision uploads nothing
    Bump(r, 2);
    EXPECT_EQ(CounterValue("hexworld_view.upload_count"), 2u);
    EXPECT_EQ(CounterValue("hexworld_view.upload_count"), r.view->UploadCount());
    r.view->UnregisterMetrics(reg);
}

TEST(HexWorldViewMetrics, DroppedLinesGaugeTracksTheLargestDroppedCount)
{
    Rig r;
    auto& reg = MetricRegistry::Instance();
    r.view->RegisterMetrics(reg);
    r.draw.dropped = 7;
    r.Frame();
    EXPECT_EQ(GaugeValue("hexworld_view.dropped_lines"), 7.0);
    r.draw.dropped = 3;
    r.Frame();
    EXPECT_EQ(GaugeValue("hexworld_view.dropped_lines"), 7.0);   // the largest seen, like DroppedCount()
    r.view->UnregisterMetrics(reg);
}

TEST(HexWorldViewMetrics, ReadFailuresCountTheSizeMismatchGuard)
{
    SkewingOffer sim({ 8, 6 });
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    Dia::CellLayers::Testing::FakePuId() = 1;
    HexWorldView::Deps d;
    d.registry = &registry;
    d.cellField = &cellField;
    d.sources.push_back({ &sim, "Fake" });
    d.config = HexWorldViewConfig::LoadFromJson(Parse(R"({"fields":[{"id":"fake.height"}]})"), "test_view.json", d.sources.data(),
        1u, nullptr, HexWorldViewConfig::DefaultReservedKeys());
    d.defaultLayerId = "fake.height";
    d.windowSize = []() { return Vector2D(1280.0f, 720.0f); };
    HexWorldView view(d);
    ASSERT_TRUE(view.Build());
    FakeDebugDraw draw;
    auto& reg = MetricRegistry::Instance();
    view.RegisterMetrics(reg);
    view.DebugLayer().Draw(draw);
    EXPECT_EQ(view.ReadFailures(), 0u);
    EXPECT_EQ(CounterValue("hexworld_view.read_failures"), 0u);

    sim.Arm();
    sim.SetRevision(2);
    view.DebugLayer().Draw(draw);   // version callback skews Dimensions() after the size check, before the read
    EXPECT_GE(view.ReadFailures(), 1u);
    EXPECT_EQ(CounterValue("hexworld_view.read_failures"), view.ReadFailures());
    view.UnregisterMetrics(reg);
}

TEST(HexWorldViewMetrics, UnregisterLeavesNothingAndIsIdempotent)
{
    Rig r;
    auto& reg = MetricRegistry::Instance();
    r.view->RegisterMetrics(reg);
    r.Frame();
    r.view->UnregisterMetrics(reg);
    EXPECT_EQ(reg.FindCounter(Dia::Core::StringCRC("hexworld_view.upload_count")), nullptr);
    EXPECT_EQ(reg.FindCounter(Dia::Core::StringCRC("hexworld_view.read_failures")), nullptr);
    EXPECT_EQ(reg.FindGauge(Dia::Core::StringCRC("hexworld_view.dropped_lines")), nullptr);
    r.view->UnregisterMetrics(reg);   // second call is harmless
    r.Frame();                        // drawing with nothing registered is harmless
}

TEST(HexWorldViewMetrics, DrawingWithoutRegistrationNeverTouchesTheRegistry)
{
    Rig r;
    r.Frame();
    EXPECT_EQ(MetricRegistry::Instance().FindCounter(Dia::Core::StringCRC("hexworld_view.upload_count")), nullptr);
}

TEST(HexWorldViewMetrics, ReRegisterRevivesZeroedAndCountsFromThere)
{
    Rig r;
    auto& reg = MetricRegistry::Instance();
    r.view->RegisterMetrics(reg);
    r.Frame();
    r.view->UnregisterMetrics(reg);
    r.view->RegisterMetrics(reg);
    EXPECT_EQ(CounterValue("hexworld_view.upload_count"), 0u);
    Bump(r, 2);
    EXPECT_EQ(CounterValue("hexworld_view.upload_count"), 1u);
    r.view->UnregisterMetrics(reg);
}

TEST(HexWorldViewMetrics, DestructorLeavesRegisteredMetricsUntouchedButSafe)
{
    auto& reg = MetricRegistry::Instance();
    {
        Rig r;
        r.view->RegisterMetrics(reg);
        r.Frame();
        r.view->UnregisterMetrics(reg);
    }
    EXPECT_EQ(reg.FindCounter(Dia::Core::StringCRC("hexworld_view.upload_count")), nullptr);
}

// ---- Task 9: exhaustive gap audit, edge tests (AC 3, 3a, 3b, 3c, 11, 13, 14) ----

namespace
{
// A second loaded system ("weather"): two continuous fields under the ids it is given, its own revision and availability.
class EdgeOffer : public IHexWorldFieldOffer
{
public:
    EdgeOffer(GridDimensions dims, std::string a, std::string b) : mDims(dims), mIds{ std::move(a), std::move(b) } {}
    void SetAvailability(bool ready, const char* reason) { mAvail = { ready, reason }; }
    void SetRevision(uint64_t r) { mRevision = r; }
    uint32_t Reads() const { return mReads; }

    GridDimensions Dimensions() const override { return mDims; }
    uint64_t       Revision() const override { return mRevision; }
    Availability   GetAvailability() const override { return mAvail; }
    uint32_t       OfferCount() const override { return 2; }
    FieldOffer     OfferAt(uint32_t i) const override
    {
        return { mIds[i].c_str(), "Weather", FieldKind::Continuous, 0, &Read, &Version, const_cast<EdgeOffer*>(this) };
    }
private:
    static void Read(void* c, float* out, uint32_t n)
    {
        ++static_cast<EdgeOffer*>(c)->mReads;
        for (uint32_t i = 0; i < n; ++i) { out[i] = 0.5f; }
    }
    static uint64_t Version(void* c) { return static_cast<EdgeOffer*>(c)->mRevision; }
    GridDimensions mDims;
    std::string    mIds[2];
    uint64_t       mRevision = 0;
    Availability   mAvail = { true, "" };
    uint32_t       mReads = 0;
};

// Terrain (FakeHexWorldFieldOffer, owner "Terrain") plus optionally weather (EdgeOffer, owner "Weather"), in that source order.
struct EdgeRig
{
    FakeHexWorldFieldOffer terrain{ { 8, 6 } };
    EdgeOffer weather{ { 8, 6 }, "weather.rain", "weather.temp" };
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    FakeMirrorRegistrar registrar;
    RecordingDraw draw;
    Vector2D window{ 1280.0f, 720.0f };
    float camX = 0, camY = 0, camZoom = 1;
    std::unique_ptr<HexWorldView> view;
    HexWorldViewConfigResult cfg;

    EdgeRig(const char* configJson, bool withTerrain, bool withWeather, bool build = true)
    {
        Dia::CellLayers::Testing::FakePuId() = 1;
        HexWorldView::Deps d;
        d.registry = &registry;
        d.cellField = &cellField;
        d.registrar = &registrar;
        if (withTerrain) { d.sources.push_back({ &terrain, "Terrain" }); }
        if (withWeather) { d.sources.push_back({ &weather, "Weather" }); }
        d.config = HexWorldViewConfig::LoadFromJson(Parse(configJson), "edge_view.json", d.sources.data(),
            static_cast<uint32_t>(d.sources.size()), nullptr, HexWorldViewConfig::DefaultReservedKeys());
        cfg = d.config;
        d.defaultLayerId = "fake.height";
        d.windowSize = [this]() { return window; };
        d.getCamera = [this](float& x, float& y, float& z) { x = camX; y = camY; z = camZoom; };
        d.setCamera = [this](float x, float y, float z) { camX = x; camY = y; camZoom = z; };
        d.readInput = [](HexWorldView::InputSnapshot&) { return false; };
        view = std::make_unique<HexWorldView>(d);
        if (build) { view->Build(); }
    }
    void Frame() { view->Update(Ctx()); view->DebugLayer().Draw(draw); }
    std::vector<std::string> LayerIds() const
    {
        std::vector<std::string> ids;
        view->ListLayers([&](const HexWorldView::LayerInfo& l) { ids.push_back(l.id); });
        return ids;
    }
};

const char* kTerrainAndWeather = R"({"fields":[
    {"id":"fake.height"},{"id":"fake.biome","hotkey":"b"},
    {"id":"weather.rain","hotkey":"r"},{"id":"weather.temp","hotkey":"t"}]})";
}

TEST(HexWorldViewEdge, ConfigWithoutAFieldsListFailsWithNoLayersAndNothingRegistered)
{
    EdgeRig r(R"({})", true, false);
    EXPECT_FALSE(r.view->IsBuilt());
    EXPECT_GT(r.cfg.ErrorCount(), 0u);
    EXPECT_EQ(r.view->LayerCount(), 0u);
    EXPECT_EQ(r.view->HealthState(), HealthStatus::kFailing);
    EXPECT_STREQ(r.view->ActiveLayer(), "");
    EXPECT_FALSE(r.view->OnHotkey("b"));
    EXPECT_FALSE(r.view->SetLayer("fake.height"));
    EXPECT_EQ(r.registry.LayerCount(), 0u);
    EXPECT_EQ(r.registry.GridCount(), 0u);
    EXPECT_EQ(r.registrar.Count(), 0u);
    r.Frame();   // Update and Draw on a view that never built are harmless
    EXPECT_EQ(r.view->UploadCount(), 0u);
}

TEST(HexWorldViewEdge, NoSystemsLoadedMeansEmptyPickerNoHotkeysAndNoCellsCommands)
{
    EdgeRig r(kTerrainAndWeather, false, false);
    EXPECT_FALSE(r.view->IsBuilt());
    EXPECT_EQ(r.cfg.layers.size(), 0u);
    EXPECT_EQ(r.cfg.Count(ViewConfigIssue::UnknownOfferId), 4u);   // every id unknown, each named
    EXPECT_TRUE(r.LayerIds().empty());
    for (const char* k : { "b", "r", "t" }) { EXPECT_FALSE(r.view->OnHotkey(k)) << k; }
    EXPECT_EQ(r.registry.LayerCount(), 0u);
    EXPECT_TRUE(r.registrar.Names().empty());
    EXPECT_EQ(r.view->HealthState(), HealthStatus::kFailing);
    r.view->Teardown();   // nothing built: still clean
}

TEST(HexWorldViewEdge, AbsentSystemAddsFieldsWithNoChangeToTheTerrainView)
{
    EdgeRig without(kTerrainAndWeather, true, false);
    EdgeRig with(kTerrainAndWeather, true, true);
    ASSERT_TRUE(without.view->IsBuilt());
    ASSERT_TRUE(with.view->IsBuilt());

    // Without weather: two terrain layers, no weather field, hotkey or command anywhere.
    EXPECT_EQ(without.LayerIds(), (std::vector<std::string>{ "fake.height", "fake.biome" }));
    EXPECT_FALSE(without.view->OnHotkey("r"));
    EXPECT_EQ(without.registry.Find(Dia::Core::StringCRC("weather.rain")), nullptr);
    for (const std::string& n : without.registrar.Names()) { EXPECT_EQ(n.find("weather"), std::string::npos) << n; }
    EXPECT_EQ(without.cfg.Count(ViewConfigIssue::UnknownOfferId), 2u);

    // With weather: its fields are added after the terrain ones, the terrain part is unchanged, same commands.
    EXPECT_EQ(with.LayerIds(), (std::vector<std::string>{ "fake.height", "fake.biome", "weather.rain", "weather.temp" }));
    EXPECT_EQ(with.registrar.Names(), without.registrar.Names());
    EXPECT_STREQ(with.view->ActiveLayer(), without.view->ActiveLayer());
    EXPECT_EQ(with.cfg.Count(ViewConfigIssue::UnknownOfferId), 0u);
    EXPECT_TRUE(with.view->OnHotkey("r"));
    EXPECT_STREQ(with.view->ActiveLayer(), "weather.rain");
}

TEST(HexWorldViewEdge, OneSystemNotReadyDisablesOnlyItsLayersAndHotkeysAndFallsBackThenStaysPut)
{
    EdgeRig r(kTerrainAndWeather, true, true);
    ASSERT_TRUE(r.view->OnHotkey("t"));
    r.Frame();
    EXPECT_STREQ(r.view->ActiveLayer(), "weather.temp");

    r.weather.SetAvailability(false, "weather spinning up");
    r.Frame();
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");       // fell back to the default terrain layer
    EXPECT_EQ(r.view->FallbackCount(), 1u);
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l)
    {
        const bool isWeather = std::string(l.id).rfind("weather.", 0) == 0;
        EXPECT_EQ(l.enabled, !isWeather) << l.id;
        if (isWeather) { EXPECT_STREQ(l.reason, "weather spinning up"); }
    });
    EXPECT_FALSE(r.view->OnHotkey("r"));                      // weather hotkeys inert
    EXPECT_TRUE(r.view->OnHotkey("b"));                       // terrain hotkeys still work
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.biome");
    EXPECT_EQ(r.view->FallbackCount(), 1u);                   // the fallback was logged and counted once

    r.weather.SetAvailability(true, "");
    r.Frame();
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.biome");        // ready again never moves the active layer
    uint32_t enabled = 0;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l) { enabled += l.enabled ? 1u : 0u; });
    EXPECT_EQ(enabled, 4u);
    EXPECT_TRUE(r.view->OnHotkey("r"));
}

TEST(HexWorldViewEdge, ReservedHotkeyIsRefusedButTheLayerIsStillInThePickerAndSelectable)
{
    Rig r(R"({"fields":[{"id":"fake.height"},{"id":"fake.biome","hotkey":"W"}]})");
    bool listed = false;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l)
    {
        if (std::string(l.id) == "fake.biome") { listed = true; EXPECT_STREQ(l.hotkey, ""); EXPECT_TRUE(l.enabled); }
    });
    EXPECT_TRUE(listed);
    EXPECT_FALSE(r.view->OnHotkey("w"));
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");
    EXPECT_TRUE(r.view->SetLayer("fake.biome"));
}

TEST(HexWorldViewEdge, DuplicateHotkeyFirstEntryWinsInTheView)
{
    Rig r(R"({"fields":[{"id":"fake.height"},{"id":"fake.biome","hotkey":"x"},{"id":"fake.height","hotkey":"x"}]})");
    // The duplicate layer id collapses; the one key stays with the first claimant.
    ASSERT_TRUE(r.view->OnHotkey("x"));
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.biome");
}

TEST(HexWorldViewEdge, SameLabelFromTwoOwnersIsQualifiedAndEachHotkeyGoesToItsOwnEntry)
{
    EdgeRig r(R"({"fields":[
        {"id":"fake.height","label":"Temperature","hotkey":"h"},
        {"id":"weather.rain","label":"Temperature","hotkey":"t"}]})", true, true);
    std::vector<std::string> labels;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l) { labels.push_back(l.label); });
    ASSERT_EQ(labels.size(), 2u);
    EXPECT_EQ(labels[0], "Temperature (Terrain)");
    EXPECT_EQ(labels[1], "Temperature (Weather)");
    ASSERT_TRUE(r.view->OnHotkey("t"));
    EXPECT_STREQ(r.view->ActiveLayer(), "weather.rain");
    ASSERT_TRUE(r.view->OnHotkey("h"));
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");
}

TEST(HexWorldViewEdge, TwoViewsAliveAreIndependent)
{
    Rig a;
    Rig b;
    ASSERT_NE(&a.registry, &b.registry);
    a.Frame();
    b.Frame();
    ASSERT_TRUE(a.view->SetLayer("fake.biome"));
    EXPECT_STREQ(a.view->ActiveLayer(), "fake.biome");
    EXPECT_STREQ(b.view->ActiveLayer(), "fake.height");        // no shared active-layer state

    const uint32_t bUploads = b.view->UploadCount();
    a.sim.SetRevision(7);
    a.Frame();
    b.Frame();
    EXPECT_GT(a.view->UploadCount(), 0u);
    EXPECT_EQ(b.view->UploadCount(), bUploads);                // b's sim did not change, b uploads nothing
    EXPECT_EQ(b.sim.ReadCount(0), 1u);

    a.sim.SetDimensions({ 10, 7 });
    a.Frame();
    b.Frame();
    EXPECT_EQ(a.view->Grid().Dimensions().width, 10);
    EXPECT_EQ(b.view->Grid().Dimensions().width, 8);           // a's rebuild left b's grid alone

    a.view->Teardown();
    EXPECT_EQ(a.registrar.Count(), 0u);
    EXPECT_GT(b.registrar.Count(), 0u);                        // b's commands and layers survive a's teardown
    EXPECT_EQ(b.registry.LayerCount(), 2u);
    b.sim.SetRevision(3);
    b.Frame();
    b.Frame();
    EXPECT_EQ(b.view->UploadCount(), bUploads + 1);
    EXPECT_EQ(b.view->HealthState(), HealthStatus::kOK);
}

TEST(HexWorldViewEdge, TwoViewsOnOneCellFieldRegistryBalanceCreatesAndDestroys)
{
    Dia::Graphics::CellFieldRegistry shared;
    Dia::CellLayers::CellLayerRegistry regA{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    Dia::CellLayers::CellLayerRegistry regB{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    Dia::CellLayers::Testing::FakePuId() = 1;
    FakeHexWorldFieldOffer simA{ { 8, 6 } }, simB{ { 5, 5 } };
    FakeDebugDraw drawA, drawB;
    auto make = [&](Dia::CellLayers::CellLayerRegistry& reg, FakeHexWorldFieldOffer& sim)
    {
        HexWorldView::Deps d;
        d.registry = &reg;
        d.cellField = &shared;
        d.sources.push_back({ &sim, "Fake" });
        d.config = HexWorldViewConfig::LoadFromJson(Parse(kBothFields), "t.json", d.sources.data(), 1, nullptr,
            HexWorldViewConfig::DefaultReservedKeys());
        d.defaultLayerId = "fake.height";
        d.windowSize = []() { return Vector2D(800.0f, 600.0f); };
        d.getCamera = [](float& x, float& y, float& z) { x = 0; y = 0; z = 1; };
        d.setCamera = [](float, float, float) {};
        d.readInput = [](HexWorldView::InputSnapshot&) { return false; };
        return std::make_unique<HexWorldView>(d);
    };
    auto a = make(regA, simA);
    auto b = make(regB, simB);
    ASSERT_TRUE(a->Build());
    ASSERT_TRUE(b->Build());
    for (int i = 0; i < 3; ++i)
    {
        a->Update(Ctx()); a->DebugLayer().Draw(drawA);
        b->Update(Ctx()); b->DebugLayer().Draw(drawB);
    }
    simA.SetDimensions({ 9, 9 });
    a->Update(Ctx()); a->DebugLayer().Draw(drawA);
    a.reset();                                                 // a leaves; b keeps drawing
    b->Update(Ctx()); b->DebugLayer().Draw(drawB);
    EXPECT_TRUE(b->IsBuilt());
    b.reset();
    EXPECT_EQ(shared.GetStats().creates, shared.GetStats().destroys);
}

TEST(HexWorldViewEdge, EntryPointsBeforeBuildAndAfterTeardownAreInertNotCrashes)
{
    Rig r(kBothFields, nullptr, false);   // constructed, never built
    EXPECT_STREQ(r.view->ActiveLayer(), "");
    EXPECT_FALSE(r.view->SetLayer("fake.height"));
    EXPECT_FALSE(r.view->OnHotkey("b"));
    EXPECT_FALSE(r.view->SelectCell(0, 0));
    EXPECT_FALSE(r.view->HasSelection());
    EXPECT_EQ(r.view->HeldUploadCount(), 0u);
    r.Frame();
    r.view->OnSizeChanged();
    r.view->CompleteTransition();
    r.view->Teardown();
    EXPECT_EQ(r.registry.LayerCount(), 0u);
    EXPECT_EQ(r.registry.GridCount(), 0u);

    ASSERT_TRUE(r.view->Build());   // building after all of that works and registers exactly once
    EXPECT_EQ(r.registry.LayerCount(), 2u);
    r.view->Teardown();
    r.Frame();
    EXPECT_FALSE(r.view->SetLayer("fake.biome"));
    EXPECT_FALSE(r.view->OnHotkey("b"));
    EXPECT_EQ(r.registry.LayerCount(), 0u);
}

TEST(HexWorldViewEdge, TeardownMidFadeThenRebuildStartsCleanWithNoStaleFade)
{
    Rig r(R"({"fields":[{"id":"fake.height"},{"id":"fake.biome","hotkey":"b"}],"transition_ms":1000})");
    r.view->SetTransitionMs(1000.0f);
    r.Frame();
    r.sim.SetRevision(2);
    r.nowMs = 100.0;
    r.Frame();
    ASSERT_TRUE(r.view->IsTransitioning());
    r.view->Teardown();
    EXPECT_FALSE(r.view->IsTransitioning());
    EXPECT_EQ(r.cellField.GetStats().creates, r.cellField.GetStats().destroys);
    ASSERT_TRUE(r.view->Build());
    EXPECT_FALSE(r.view->IsTransitioning());
    EXPECT_EQ(r.view->HeldUploadCount(), 1u);
    r.nowMs = 200.0;
    r.Frame();
    ASSERT_FALSE(r.draw.requests.empty());
    EXPECT_EQ(r.view->LastDrawn().size(), 1u);                 // only the active layer: no Previous layer left over
    r.view->Teardown();
    EXPECT_EQ(r.cellField.GetStats().creates, r.cellField.GetStats().destroys);
}

TEST(HexWorldViewEdge, SizeChangeMidFadeWithTerrainShadeOnLeavesOneConsistentFrame)
{
    Rig r;
    r.view->SetTransitionMs(1000.0f);
    r.view->SetTerrainShade(true);
    r.view->SetShadeStrength(0.5f);
    ASSERT_TRUE(r.view->SetLayer("fake.biome"));
    r.Frame();
    r.sim.SetRevision(2);
    r.nowMs = 100.0;
    r.Frame();
    ASSERT_TRUE(r.view->IsTransitioning());
    r.sim.SetDimensions({ 11, 5 });
    r.nowMs = 200.0;
    r.Frame();
    EXPECT_FALSE(r.view->IsTransitioning());
    EXPECT_EQ(r.view->HeldUploadCount(), 1u);
    EXPECT_EQ(r.view->Grid().Dimensions().width, 11);
    for (const auto& d : r.view->LastDrawn()) { EXPECT_NE(d.role, HexWorldView::DrawnLayer::Role::Previous); }
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.biome");
    r.view->Teardown();
    EXPECT_EQ(r.cellField.GetStats().creates, r.cellField.GetStats().destroys);
}

TEST(HexWorldViewEdge, OfferWithZeroDimensionsDoesNotCrashAndRecoversWhenItGrows)
{
    Rig r;
    r.sim.SetDimensions({ 0, 0 });
    r.Frame();
    r.Frame();
    r.sim.SetDimensions({ 8, 6 });
    r.Frame();
    r.Frame();
    EXPECT_TRUE(r.view->IsBuilt());
    EXPECT_EQ(r.view->Grid().Dimensions().width, 8);
    r.view->Teardown();
    EXPECT_EQ(r.cellField.GetStats().creates, r.cellField.GetStats().destroys);
}

TEST(HexWorldViewEdge, BuildBeforeTheSimHasAWorldHoldsAPlaceholderGridThenAdoptsTheRealSize)
{
    Rig r(kBothFields, nullptr, false);
    r.sim.SetDimensions({ 0, 0 });
    ASSERT_TRUE(r.view->Build());
    r.Frame();
    EXPECT_EQ(r.view->Grid().Dimensions().width, 1);
    r.sim.SetDimensions({ 8, 6 });
    r.Frame();
    r.Frame();
    EXPECT_EQ(r.view->Grid().Dimensions().width, 8);
    EXPECT_EQ(r.view->Grid().Dimensions().height, 6);
    EXPECT_STREQ(r.view->ActiveLayer(), "fake.height");
}

#endif // DIA_DEBUG
