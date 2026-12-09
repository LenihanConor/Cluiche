// Spec: docs/specs/features/draoi/extract-hexworld-view.md (AC 1, 5, 10, 11, 14; task 4)
// HexWorldView over fakes: a fake sim (FakeHexWorldFieldOffer), in-process CellLayerRegistry + CellFieldRegistry,
// FakeMirrorRegistrar, FakeDebugDraw and port lambdas. No game code, no modules.
#include <gtest/gtest.h>

#include <DraoiHexWorldView/HexWorldView.h>
#include <DraoiHexWorld/Testing/FakeHexWorldFieldOffer.h>

#include <DiaCellLayers/Testing/CellLayerTestSupport.h>
#include <DiaCellLayers/Testing/FakeDebugDraw.h>
#include <DiaCellLayers/Testing/FakeMirrorRegistrar.h>

#include <memory>
#include <sstream>
#include <string>
#include <thread>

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

struct Rig
{
    FakeHexWorldFieldOffer sim{ { 8, 6 } };
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    FakeMirrorRegistrar registrar;
    FakeDebugDraw draw;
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
        d.readInput = [this](HexWorldView::InputSnapshot& s) { s = input; return haveInput; };
        view = std::make_unique<HexWorldView>(d);
        if (build) { EXPECT_TRUE(view->Build()); }
    }

    // One frame like the host application: Update then Draw (the debug layer manager calls DebugLayer().Draw).
    void Frame()
    {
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
    EXPECT_EQ(r.registry.OverlayCount(), 0u);   // overlay hosting is a later task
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
