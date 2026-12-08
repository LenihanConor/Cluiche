// ViewerSection + CowDebugSectionSet::SetViewerDomain (spec AC 9): the section registers only while a source is set,
// carries only the domain id, and the domain's own state stays the single copy of the viewer data.
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaCellLayers/CellLayerViewerDomain.h>
#include <DiaCellLayers/LayerUploader.h>
#include <DiaGraphics/CellField/CellFieldRegistry.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <Modules/DebugSections/CowDebugSectionSet.h>
#include <Modules/DebugSections/ViewerSection.h>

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

} // namespace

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
