// CowDebugSections: tool-ref resolver (resolved + dead per kind, stub registries) and the section set
// (registers, unregisters on stop, restores a null resolver, absent owner -> no section).
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaGraphics/CellField/CellGridDesc.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <Debug/DebugSections/CowDebugSectionSet.h>
#include <Debug/DebugSections/CowToolRefResolver.h>

using namespace CoW::DebugSections;
using Dia::Core::StringCRC;
using Dia::VisualDebugger::ToolRefKind;

namespace {

struct ApiScope
{
    bool initialisedHere;
    ApiScope() : initialisedHere(!Dia::API::IsInitialized()) { if (initialisedHere) Dia::API::Initialize(); }
    ~ApiScope() { if (initialisedHere) Dia::API::Shutdown(); }
};

Dia::API::CommandInfo MakeCommand(const char* name)
{
    Dia::API::CommandInfo info{};
    info.name = StringCRC(name);
    info.meta.description = "stub";
    info.meta.category = "test";
    info.meta.owner = "CowDebugSectionsTest";
    info.version = "1";
    info.example = "";
    info.callback = [](const Dia::API::CommandArgs&) { return 0; };
    info.meta.noArgs = true;
    return info;
}

class StubSection : public Dia::VisualDebugger::ISection
{
public:
    explicit StubSection(const char* id) : mId(id) {}
    StringCRC GetId() const override { return mId; }
    const char* GetDisplayName() const override { return "stub"; }
    void GetJSONState(Json::Value&) override {}
    void OnCommand(StringCRC, const Json::Value&) override {}
private:
    StringCRC mId;
};

} // namespace

TEST(CowDebugSections, ResolverCommandResolvedThenDead)
{
    ApiScope api;
    CowToolRefResolver resolver;
    ASSERT_TRUE(Dia::API::RegisterCommand(MakeCommand("cow.test.debugsections.cmd")));
    EXPECT_TRUE(resolver.IsResolved(ToolRefKind::kCommand, StringCRC("cow.test.debugsections.cmd")));
    ASSERT_TRUE(Dia::API::UnregisterCommand(StringCRC("cow.test.debugsections.cmd")));
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kCommand, StringCRC("cow.test.debugsections.cmd")));
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kCommand, StringCRC("cow.test.debugsections.never")));
}

TEST(CowDebugSections, ResolverMetricResolvedForEachKindAndDeadWhenUnknown)
{
    CowToolRefResolver resolver;
    auto& reg = Dia::Observation::Metric::MetricRegistry::Instance();
    const float bounds[] = {1.0f, 2.0f};
    reg.RegisterCounter(StringCRC("cow.test.debugsections.counter"));
    reg.RegisterGauge(StringCRC("cow.test.debugsections.gauge"));
    reg.RegisterHistogram(StringCRC("cow.test.debugsections.histogram"), bounds, 2);
    EXPECT_TRUE(resolver.IsResolved(ToolRefKind::kMetric, StringCRC("cow.test.debugsections.counter")));
    EXPECT_TRUE(resolver.IsResolved(ToolRefKind::kMetric, StringCRC("cow.test.debugsections.gauge")));
    EXPECT_TRUE(resolver.IsResolved(ToolRefKind::kMetric, StringCRC("cow.test.debugsections.histogram")));
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kMetric, StringCRC("cow.test.debugsections.unknown_metric")));
}

TEST(CowDebugSections, ResolverLayerResolvedDeadAndNoRegistry)
{
    Dia::Graphics::CellGridDesc grid;
    grid.width = 1;
    grid.height = 1;
    Dia::CellLayers::CellLayerRegistry registry;
    Dia::CellLayers::CellLayerDesc desc;
    desc.id = StringCRC("cow.test.layer");
    desc.grid = &grid;
    ASSERT_EQ(registry.Register(desc), Dia::CellLayers::CellRegisterResult::Ok);

    CowToolRefResolver resolver;
    // No provider at all: every layer ref is unresolved.
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kLayer, StringCRC("cow.test.layer")));

    const Dia::CellLayers::CellLayerRegistry* current = &registry;
    resolver.SetLayerRegistryProvider([&current]() { return current; });
    EXPECT_TRUE(resolver.IsResolved(ToolRefKind::kLayer, StringCRC("cow.test.layer")));
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kLayer, StringCRC("cow.test.layer_missing")));

    current = nullptr;   // registry withdrawn
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kLayer, StringCRC("cow.test.layer")));
}

TEST(CowDebugSections, ResolverParamUsesProviderAndIsUnresolvedWithout)
{
    CowToolRefResolver resolver;
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kParam, StringCRC("weather.wind")));
    resolver.SetParamProvider([](StringCRC id) { return id == StringCRC("weather.wind"); });
    EXPECT_TRUE(resolver.IsResolved(ToolRefKind::kParam, StringCRC("weather.wind")));
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kParam, StringCRC("weather.rain")));
}

TEST(CowDebugSections, ResolverWarnsOncePerDeadRefAndRearmsAfterResolving)
{
    CowToolRefResolver resolver;
    bool present = false;
    resolver.SetParamProvider([&present](StringCRC) { return present; });
    const StringCRC id("cow.test.warn_once");
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kParam, id));
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kParam, id));
    EXPECT_EQ(resolver.WarnedDeadRefCount(), 1u);
    EXPECT_FALSE(resolver.IsResolved(ToolRefKind::kMetric, StringCRC("cow.test.warn_once_metric")));
    EXPECT_EQ(resolver.WarnedDeadRefCount(), 2u);

    present = true;
    EXPECT_TRUE(resolver.IsResolved(ToolRefKind::kParam, id));
    EXPECT_EQ(resolver.WarnedDeadRefCount(), 1u);   // re-armed
}

TEST(CowDebugSections, SetStartInstallsResolverAndStopRestoresNull)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    int calls = 0;
    const Dia::VisualDebugger::IToolRefResolver* installed = nullptr;
    CowDebugSectionSet set;
    set.Start(registry, [&](const Dia::VisualDebugger::IToolRefResolver* r) { installed = r; ++calls; }, {});
    EXPECT_TRUE(set.IsStarted());
    EXPECT_EQ(installed, &set.Resolver());
    EXPECT_EQ(calls, 1);

    set.Stop();
    EXPECT_FALSE(set.IsStarted());
    EXPECT_EQ(installed, nullptr);
    EXPECT_EQ(calls, 2);

    set.Stop();   // idempotent: no second restore
    EXPECT_EQ(calls, 2);
}

TEST(CowDebugSections, SetWithNoOwnersRegistersNoSectionsAndLeavesForeignSectionsAlone)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    StubSection foreign("foreign");
    ASSERT_TRUE(registry.Register(foreign));

    CowDebugSectionSet set;
    set.Start(registry, nullptr, {});
    EXPECT_EQ(set.SectionCount(), 0u);     // absent owners: section absent
    EXPECT_EQ(registry.GetCount(), 1);

    set.Stop();
    EXPECT_EQ(registry.GetCount(), 1);
    EXPECT_NE(registry.Find(StringCRC("foreign")), nullptr);
}

TEST(CowDebugSections, SetDoubleStartIsIgnored)
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    int calls = 0;
    CowDebugSectionSet set;
    set.Start(registry, [&](const Dia::VisualDebugger::IToolRefResolver*) { ++calls; }, {});
    set.Start(registry, [&](const Dia::VisualDebugger::IToolRefResolver*) { ++calls; }, {});
    EXPECT_EQ(calls, 1);
}

TEST(CowDebugSections, SetDetachDropsWithoutTouchingRegistryOrResolver)
{
    int calls = 0;
    auto registry = std::make_unique<Dia::VisualDebugger::DebugSectionRegistry>();
    CowDebugSectionSet set;
    set.Start(*registry, [&](const Dia::VisualDebugger::IToolRefResolver*) { ++calls; }, {});
    registry.reset();   // owner gone
    set.Detach();
    EXPECT_FALSE(set.IsStarted());
    set.Stop();          // must not touch the dead registry
    EXPECT_EQ(calls, 1);
}

#endif // DIA_DEBUG
