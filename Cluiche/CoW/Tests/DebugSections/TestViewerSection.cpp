// ViewerSection + CowDebugSectionSet::SetViewerDomain (spec AC 9): the section registers only while a source is set,
// carries only the domain id, and the domain's own state stays the single copy of the viewer data.
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaCellLayers/CellLayerViewerDomain.h>
#include <DiaCellLayers/LayerUploader.h>
#include <DiaGraphics/CellField/CellFieldRegistry.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <Debug/DebugSections/CowDebugSectionSet.h>
#include <Debug/DebugSections/ViewerSection.h>
#include <World/WorldGen/IWorldGenView.h>

using namespace CoW::DebugSections;
using Dia::Core::StringCRC;

namespace {

struct ViewerRig
{
    Dia::CellLayers::CellLayerRegistry registry;
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::LayerUploader uploader{cellField, nullptr};
    Dia::CellLayers::CellLayerViewerDomain domain{registry, uploader, nullptr};
};

// A view that offers two systems (one not ready) and the four looks, enough to drive the section's look block.
struct LookView : CoW::IWorldGenView
{
    bool SelectCell(int x, int y) override
    {
        ++selectCalls;
        lastX = x;
        lastY = y;
        return x >= 0 && x < 10 && y >= 0 && y < 10;   // a 10 x 10 grid
    }
    int selectCalls = 0;
    int lastX = -1;
    int lastY = -1;
    void ClearSelection() override {}
    bool HasSelection() override { return false; }
    bool GetSelection(int&, int&) override { return false; }
    bool SetColourMode(const char*) override { return false; }
    const char* GetColourMode() override { return "worldgen.relief"; }
    void ListColourModes(const std::function<void(const char*)>&) override {}
    bool SetOverlayEnabled(const char*, bool) override { return false; }
    void ListOverlays(const std::function<void(const char*, bool, bool)>&) override {}

    void ListLayers(const std::function<void(const Draoi::HexWorld::HexWorldView::LayerInfo&)>& fn) override
    {
        using LI = Draoi::HexWorld::HexWorldView::LayerInfo;
        fn(LI{ "worldgen.relief", "Relief", "Terrain", "World Generation", "", true, "", true });
        fn(LI{ "worldgen.elevation", "Elevation", "Terrain", "World Generation", "e", true, "", false });
        fn(LI{ "weather.precip", "Precipitation", "Climate", "Weather", "", false, "weather spinning up", false });
    }
    void ListLooks(const std::function<void(const Draoi::HexWorld::HexWorldView::LookInfo&)>& fn) override
    {
        using LK = Draoi::HexWorld::HexWorldView::LookInfo;
        fn(LK{ "transition_ms", "Week blend", false, blend, true, 0.0f, 1500.0f, true, "" });
        fn(LK{ "terrain_shade", "Terrain under layer", true, shade ? 1.0f : 0.0f, false, 0.0f, 1.0f, true, "" });
    }
    bool SetLook(const char* id, float value) override
    {
        lastId = id ? id : "";
        lastValue = value;
        if (lastId == "transition_ms") { blend = value; return true; }
        if (lastId == "terrain_shade") { shade = value >= 0.5f; return true; }
        return false;
    }
    float blend = 200.0f;
    bool shade = false;
    std::string lastId;
    float lastValue = -1.0f;
};

} // namespace

TEST(ViewerSection, WithAViewTheStateCarriesSystemsAndLooks)
{
    LookView view;
    ViewerSection section(std::string("celllayers"), &view);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_EQ(out["source"].asString(), "celllayers");
    const Json::Value& systems = out["systems"];
    ASSERT_EQ(systems.size(), 2u);
    EXPECT_EQ(systems[0u]["name"].asString(), "World Generation");
    EXPECT_TRUE(systems[0u]["ready"].asBool());
    ASSERT_EQ(systems[0u]["layers"].size(), 2u);
    EXPECT_EQ(systems[0u]["layers"][1u].asString(), "worldgen.elevation");
    EXPECT_EQ(systems[1u]["name"].asString(), "Weather");
    EXPECT_FALSE(systems[1u]["ready"].asBool());
    EXPECT_EQ(systems[1u]["reason"].asString(), "weather spinning up");
    const Json::Value& looks = out["looks"];
    ASSERT_EQ(looks.size(), 2u);
    EXPECT_EQ(looks[0u]["id"].asString(), "transition_ms");
    EXPECT_EQ(looks[0u]["label"].asString(), "Week blend");
    EXPECT_EQ(looks[0u]["kind"].asString(), "float");
    EXPECT_DOUBLE_EQ(looks[0u]["value"].asDouble(), 200.0);
    EXPECT_DOUBLE_EQ(looks[0u]["max"].asDouble(), 1500.0);
    EXPECT_EQ(looks[1u]["kind"].asString(), "bool");
    EXPECT_FALSE(looks[1u].isMember("min"));   // a bool look has no range
}

TEST(ViewerSection, LookCommandSetsTheViewsValueAndTheNextStateShowsIt)
{
    LookView view;
    ViewerSection section(std::string("celllayers"), &view);
    Json::Value args(Json::objectValue);
    args["id"] = "transition_ms";
    args["value"] = 450.0;
    section.OnCommand(StringCRC("look"), args);
    EXPECT_FLOAT_EQ(view.blend, 450.0f);
    Json::Value out;
    section.GetJSONState(out);
    EXPECT_DOUBLE_EQ(out["looks"][0u]["value"].asDouble(), 450.0);

    args["id"] = "terrain_shade";
    args["value"] = true;   // a bool arrives as a JSON bool from a checkbox
    section.OnCommand(StringCRC("look"), args);
    EXPECT_TRUE(view.shade);
}

TEST(ViewerSection, LookCommandWithBadArgsOrNoViewIsANoOp)
{
    LookView view;
    ViewerSection section(std::string("celllayers"), &view);
    section.OnCommand(StringCRC("look"), Json::Value());
    Json::Value noValue(Json::objectValue);
    noValue["id"] = "transition_ms";
    section.OnCommand(StringCRC("look"), noValue);
    Json::Value noId(Json::objectValue);
    noId["value"] = 3.0;
    section.OnCommand(StringCRC("look"), noId);
    Json::Value unknown(Json::objectValue);
    unknown["id"] = "nope";
    unknown["value"] = 3.0;
    section.OnCommand(StringCRC("look"), unknown);
    EXPECT_FLOAT_EQ(view.blend, 200.0f);
    EXPECT_FALSE(view.shade);

    ViewerSection bare(std::string("celllayers"));
    Json::Value ok(Json::objectValue);
    ok["id"] = "transition_ms";
    ok["value"] = 1.0;
    bare.OnCommand(StringCRC("look"), ok);   // no view: ignored, no crash
    Json::Value out;
    bare.GetJSONState(out);
    EXPECT_FALSE(out.isMember("looks"));
    EXPECT_FALSE(out.isMember("systems"));
}

TEST(ViewerSection, SelectCommandSelectsThatCellOnTheView)
{
    LookView view;
    ViewerSection section(std::string("celllayers"), &view);
    Json::Value args(Json::objectValue);
    args["x"] = 3;
    args["y"] = 7;
    section.OnCommand(StringCRC("select"), args);
    EXPECT_EQ(view.selectCalls, 1);
    EXPECT_EQ(view.lastX, 3);
    EXPECT_EQ(view.lastY, 7);
}

TEST(ViewerSection, SelectCommandOutsideTheGridStillReachesTheViewWhichRefusesIt)
{
    LookView view;
    ViewerSection section(std::string("celllayers"), &view);
    Json::Value args(Json::objectValue);
    args["x"] = 99;
    args["y"] = 0;
    section.OnCommand(StringCRC("select"), args);   // refused by the view (returns false): logged, no crash
    EXPECT_EQ(view.selectCalls, 1);
    EXPECT_EQ(view.lastX, 99);
}

TEST(ViewerSection, SelectCommandWithBadArgsOrNoViewIsANoOp)
{
    LookView view;
    ViewerSection section(std::string("celllayers"), &view);
    section.OnCommand(StringCRC("select"), Json::Value());
    Json::Value noY(Json::objectValue);
    noY["x"] = 1;
    section.OnCommand(StringCRC("select"), noY);
    Json::Value text(Json::objectValue);
    text["x"] = "1";
    text["y"] = "2";
    section.OnCommand(StringCRC("select"), text);
    Json::Value fraction(Json::objectValue);
    fraction["x"] = 1.5;
    fraction["y"] = 2.5;
    section.OnCommand(StringCRC("select"), fraction);
    EXPECT_EQ(view.selectCalls, 0);

    ViewerSection bare(std::string("celllayers"));
    Json::Value ok(Json::objectValue);
    ok["x"] = 1;
    ok["y"] = 1;
    bare.OnCommand(StringCRC("select"), ok);   // no view: ignored, no crash
}

TEST(ViewerSection, SetViewerDomainWithAViewRegistersASectionThatCarriesLooks)
{
    ViewerRig rig;
    LookView view;
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CowDebugSectionSet set;
    set.Start(registry, nullptr, {});
    set.SetViewerDomain(&rig.domain, &view);
    Json::Value out;
    registry.Find(StringCRC("viewer"))->GetJSONState(out);
    EXPECT_EQ(out["looks"].size(), 2u);
}

TEST(ViewerSection, JsonCarriesOnlyTheSourceId)
{
    ViewerRig rig;
    ViewerSection section(rig.domain);
    Json::Value out;
    section.GetJSONState(out);
    ASSERT_TRUE(out.isObject());
    EXPECT_EQ(out.getMemberNames().size(), 1u);
    EXPECT_EQ(out["source"].asString(), std::string(rig.domain.GetDomainId().AsChar()));
    EXPECT_EQ(out["source"].asString(), "celllayers");   // matches the domain map entry's _id the page looks up
}

TEST(ViewerSection, IdIsViewer)
{
    ViewerSection section(std::string("x"));
    EXPECT_EQ(section.GetId(), StringCRC("viewer"));
}

TEST(ViewerSection, SetViewerDomainRegistersViewerSection)
{
    ViewerRig rig;
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CowDebugSectionSet set;
    set.Start(registry, nullptr, {});
    EXPECT_EQ(registry.Find(StringCRC("viewer")), nullptr);

    set.SetViewerDomain(&rig.domain);
    ASSERT_NE(registry.Find(StringCRC("viewer")), nullptr);
    EXPECT_EQ(set.SectionCount(), 1u);

    Json::Value out;
    registry.Find(StringCRC("viewer"))->GetJSONState(out);
    EXPECT_EQ(out["source"].asString(), "celllayers");
}

TEST(ViewerSection, SetViewerDomainNullUnregisters)
{
    ViewerRig rig;
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CowDebugSectionSet set;
    set.Start(registry, nullptr, {});
    set.SetViewerDomain(&rig.domain);
    set.SetViewerDomain(nullptr);
    EXPECT_EQ(registry.Find(StringCRC("viewer")), nullptr);
    EXPECT_EQ(set.SectionCount(), 0u);
    EXPECT_EQ(registry.GetCount(), 0);

    set.SetViewerDomain(nullptr);   // already null: no-op
    EXPECT_EQ(set.SectionCount(), 0u);
}

TEST(ViewerSection, ReSettingTheSameDomainIsIdempotent)
{
    ViewerRig rig;
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CowDebugSectionSet set;
    set.Start(registry, nullptr, {});
    set.SetViewerDomain(&rig.domain);
    set.SetViewerDomain(&rig.domain);
    EXPECT_EQ(set.SectionCount(), 1u);
    EXPECT_EQ(registry.GetCount(), 1);
}

TEST(ViewerSection, ChangingTheDomainReplacesTheSection)
{
    ViewerRig a;
    ViewerRig b;
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CowDebugSectionSet set;
    set.Start(registry, nullptr, {});
    set.SetViewerDomain(&a.domain);
    set.SetViewerDomain(&b.domain);
    EXPECT_EQ(set.SectionCount(), 1u);
    EXPECT_EQ(registry.GetCount(), 1);
}

TEST(ViewerSection, StopUnregistersViewerAndForgetsTheDomain)
{
    ViewerRig rig;
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CowDebugSectionSet set;
    set.Start(registry, nullptr, {});
    set.SetViewerDomain(&rig.domain);
    set.Stop();
    EXPECT_EQ(registry.GetCount(), 0);
    EXPECT_EQ(set.SectionCount(), 0u);

    set.Start(registry, nullptr, {});   // a stopped set does not resurrect a stale source
    EXPECT_EQ(registry.GetCount(), 0);
}

TEST(ViewerSection, SourceSetBeforeStartRegistersOnStart)
{
    ViewerRig rig;
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CowDebugSectionSet set;
    set.SetViewerDomain(&rig.domain);   // not started: remembered, nothing registered yet
    EXPECT_EQ(registry.GetCount(), 0);
    set.Start(registry, nullptr, {});
    EXPECT_NE(registry.Find(StringCRC("viewer")), nullptr);
}

TEST(ViewerSection, DetachIsSafeAfterRegistryDies)
{
    ViewerRig rig;
    auto registry = std::make_unique<Dia::VisualDebugger::DebugSectionRegistry>();
    CowDebugSectionSet set;
    set.Start(*registry, nullptr, {});
    set.SetViewerDomain(&rig.domain);
    registry.reset();
    set.Detach();
    set.SetViewerDomain(nullptr);   // no registry: must not touch it
    set.Stop();
    EXPECT_FALSE(set.IsStarted());
}

#endif // DIA_DEBUG
