////////////////////////////////////////////////////////////////////////////////
// Filename: TestDebugToolDescriptor.cpp
// Description: Unit tests for ToolDescriptor + section contributions in
//              DebugSectionRegistry (AC 6, 7, 10).
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ISection.h>
#include <DiaVisualDebugger/Domain/SectionContribution.h>
#include <DiaVisualDebugger/Domain/ToolDescriptor.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <string>
#include <vector>

namespace
{
    using Dia::Core::StringCRC;
    using Dia::VisualDebugger::ContributionKind;
    using Dia::VisualDebugger::DebugSectionRegistry;
    using Dia::VisualDebugger::ISection;
    using Dia::VisualDebugger::SectionContribution;
    using Dia::VisualDebugger::ToolDescriptor;
    using Dia::VisualDebugger::ToolRef;

    class StubSection : public ISection
    {
    public:
        explicit StubSection(const char* id) : mId(id) {}

        StringCRC   GetId() const override { return mId; }
        const char* GetDisplayName() const override { return mId.AsChar(); }
        void GetJSONState(Json::Value& out) override { out["id"] = mId.AsChar(); }
        void OnCommand(StringCRC, const Json::Value&) override {}

    private:
        StringCRC mId;
    };

    SectionContribution Make(const char* owner, ContributionKind kind, const char* id, const char* label = "")
    {
        SectionContribution c;
        c.owner = StringCRC(owner);
        c.kind  = kind;
        c.id    = StringCRC(id);
        c.label = label;
        return c;
    }

    ToolDescriptor MakeDescriptor(const char* system)
    {
        ToolDescriptor d;
        d.system = StringCRC(system);
        return d;
    }
}

TEST(DebugToolDescriptor, Descriptor_RoundTripsAllSixLists)
{
    DebugSectionRegistry reg;
    ToolDescriptor d = MakeDescriptor("weather");
    d.layers   = { { StringCRC("temp"), "Temperature" }, { StringCRC("wind"), "Wind" } };
    d.params   = { { StringCRC("p.rain"), "Rain rate" } };
    d.commands = { { StringCRC("weather.step"), "Step" } };
    d.metrics  = { { StringCRC("m.clouds"), "Clouds" } };
    d.overlays = { { StringCRC("ov.front"), "Fronts" } };
    d.cellRows = { { StringCRC("row.humid"), "Humidity" } };

    EXPECT_TRUE(reg.RegisterDescriptor(d));
    EXPECT_EQ(reg.GetDescriptorCount(), 1);

    const ToolDescriptor* f = reg.FindDescriptor(StringCRC("weather"));
    ASSERT_NE(f, nullptr);
    EXPECT_EQ(f->system, StringCRC("weather"));
    ASSERT_EQ(f->layers.size(), 2u);
    EXPECT_EQ(f->layers[0].id, StringCRC("temp"));
    EXPECT_EQ(f->layers[1].label, "Wind");
    ASSERT_EQ(f->params.size(), 1u);
    EXPECT_EQ(f->params[0].label, "Rain rate");
    ASSERT_EQ(f->commands.size(), 1u);
    EXPECT_EQ(f->commands[0].id, StringCRC("weather.step"));
    ASSERT_EQ(f->metrics.size(), 1u);
    EXPECT_EQ(f->metrics[0].label, "Clouds");
    ASSERT_EQ(f->overlays.size(), 1u);
    EXPECT_EQ(f->overlays[0].id, StringCRC("ov.front"));
    ASSERT_EQ(f->cellRows.size(), 1u);
    EXPECT_EQ(f->cellRows[0].label, "Humidity");
}

TEST(DebugToolDescriptor, Descriptor_IsStoredByCopy)
{
    DebugSectionRegistry reg;
    ToolDescriptor d = MakeDescriptor("a");
    d.layers = { { StringCRC("l"), "L" } };
    reg.RegisterDescriptor(d);
    d.layers.clear();
    EXPECT_EQ(reg.FindDescriptor(StringCRC("a"))->layers.size(), 1u);
}

TEST(DebugToolDescriptor, DuplicateSystem_RejectedKeepsFirst)
{
    DebugSectionRegistry reg;
    ToolDescriptor first = MakeDescriptor("weather");
    first.layers = { { StringCRC("temp"), "Temperature" } };
    ToolDescriptor second = MakeDescriptor("weather");
    second.layers = { { StringCRC("other"), "Other" } };

    EXPECT_TRUE(reg.RegisterDescriptor(first));
    EXPECT_FALSE(reg.RegisterDescriptor(second));
    EXPECT_EQ(reg.GetDescriptorCount(), 1);
    EXPECT_EQ(reg.FindDescriptor(StringCRC("weather"))->layers[0].id, StringCRC("temp"));
}

TEST(DebugToolDescriptor, FindDescriptor_Unknown_ReturnsNull)
{
    DebugSectionRegistry reg;
    EXPECT_EQ(reg.FindDescriptor(StringCRC("nope")), nullptr);
}

TEST(DebugToolDescriptor, UnregisterDescriptor_Unknown_ReturnsFalse)
{
    DebugSectionRegistry reg;
    EXPECT_FALSE(reg.UnregisterDescriptor(StringCRC("nope")));
}

TEST(DebugToolDescriptor, Empty_NoDescriptorsNoContributions)
{
    DebugSectionRegistry reg;
    int visits = 0;
    reg.VisitDescriptors([&](const ToolDescriptor&) { ++visits; });
    EXPECT_EQ(visits, 0);
    EXPECT_EQ(reg.GetDescriptorCount(), 0);
    EXPECT_TRUE(reg.GetContributions(StringCRC("any")).empty());
    EXPECT_EQ(reg.RemoveContributions(StringCRC("any")), 0);
}

TEST(DebugToolDescriptor, TwoSystems_ContributeToSameSection_MergeInOrder)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);

    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("weather", ContributionKind::kOverlay, "ov.front")));
    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("ecology", ContributionKind::kCellRow, "row.fauna")));
    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("weather", ContributionKind::kCellRow, "row.humid")));
    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("ecology", ContributionKind::kOverlay, "ov.range")));

    const auto& list = reg.GetContributions(StringCRC("cell"));
    ASSERT_EQ(list.size(), 4u);
    EXPECT_EQ(list[0].id, StringCRC("ov.front"));
    EXPECT_EQ(list[0].kind, ContributionKind::kOverlay);
    EXPECT_EQ(list[1].id, StringCRC("row.fauna"));
    EXPECT_EQ(list[1].kind, ContributionKind::kCellRow);
    EXPECT_EQ(list[2].owner, StringCRC("weather"));
    EXPECT_EQ(list[3].owner, StringCRC("ecology"));
}

TEST(DebugToolDescriptor, Contribute_PreservesLabel)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);
    reg.Contribute(StringCRC("cell"), Make("weather", ContributionKind::kOverlay, "ov", "Fronts"));
    EXPECT_EQ(reg.GetContributions(StringCRC("cell"))[0].label, "Fronts");
}

TEST(DebugToolDescriptor, SameOwnerKindId_Rejected_KeepsFirst)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);

    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("weather", ContributionKind::kOverlay, "ov", "First")));
    EXPECT_FALSE(reg.Contribute(StringCRC("cell"), Make("weather", ContributionKind::kOverlay, "ov", "Second")));

    const auto& list = reg.GetContributions(StringCRC("cell"));
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].label, "First");
}

TEST(DebugToolDescriptor, SameIdDifferentKindOrOwner_Accepted)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);

    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("weather", ContributionKind::kOverlay, "x")));
    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("weather", ContributionKind::kCellRow, "x")));
    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("ecology", ContributionKind::kOverlay, "x")));
    EXPECT_EQ(reg.GetContributions(StringCRC("cell")).size(), 3u);
}

TEST(DebugToolDescriptor, SameContributionOnDifferentSections_Accepted)
{
    DebugSectionRegistry reg;
    StubSection a("a"), b("b");
    reg.Register(a);
    reg.Register(b);
    EXPECT_TRUE(reg.Contribute(StringCRC("a"), Make("w", ContributionKind::kOverlay, "x")));
    EXPECT_TRUE(reg.Contribute(StringCRC("b"), Make("w", ContributionKind::kOverlay, "x")));
}

TEST(DebugToolDescriptor, Contribute_UnknownSection_ReturnsFalse)
{
    DebugSectionRegistry reg;
    EXPECT_FALSE(reg.Contribute(StringCRC("ghost"), Make("w", ContributionKind::kOverlay, "x")));
    EXPECT_TRUE(reg.GetContributions(StringCRC("ghost")).empty());
}

TEST(DebugToolDescriptor, RemoveContributions_OnlyThatOwner_ReturnsCount)
{
    DebugSectionRegistry reg;
    StubSection a("a"), b("b");
    reg.Register(a);
    reg.Register(b);

    reg.Contribute(StringCRC("a"), Make("weather", ContributionKind::kOverlay, "o1"));
    reg.Contribute(StringCRC("a"), Make("ecology", ContributionKind::kOverlay, "o2"));
    reg.Contribute(StringCRC("a"), Make("weather", ContributionKind::kCellRow, "r1"));
    reg.Contribute(StringCRC("b"), Make("weather", ContributionKind::kOverlay, "o3"));
    reg.Contribute(StringCRC("b"), Make("ecology", ContributionKind::kCellRow, "r2"));

    EXPECT_EQ(reg.RemoveContributions(StringCRC("weather")), 3);

    const auto& la = reg.GetContributions(StringCRC("a"));
    ASSERT_EQ(la.size(), 1u);
    EXPECT_EQ(la[0].owner, StringCRC("ecology"));
    const auto& lb = reg.GetContributions(StringCRC("b"));
    ASSERT_EQ(lb.size(), 1u);
    EXPECT_EQ(lb[0].id, StringCRC("r2"));

    EXPECT_EQ(reg.RemoveContributions(StringCRC("weather")), 0);
}

TEST(DebugToolDescriptor, RemoveContributions_AllowsRecontribute)
{
    DebugSectionRegistry reg;
    StubSection a("a");
    reg.Register(a);
    reg.Contribute(StringCRC("a"), Make("w", ContributionKind::kOverlay, "x"));
    reg.RemoveContributions(StringCRC("w"));
    EXPECT_TRUE(reg.Contribute(StringCRC("a"), Make("w", ContributionKind::kOverlay, "x")));
}

TEST(DebugToolDescriptor, UnregisterDescriptor_RemovesThatSystemsContributions)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);
    reg.RegisterDescriptor(MakeDescriptor("weather"));
    reg.RegisterDescriptor(MakeDescriptor("ecology"));
    reg.Contribute(StringCRC("cell"), Make("weather", ContributionKind::kOverlay, "o1"));
    reg.Contribute(StringCRC("cell"), Make("ecology", ContributionKind::kOverlay, "o2"));

    EXPECT_TRUE(reg.UnregisterDescriptor(StringCRC("weather")));
    EXPECT_EQ(reg.FindDescriptor(StringCRC("weather")), nullptr);
    EXPECT_EQ(reg.GetDescriptorCount(), 1);

    const auto& list = reg.GetContributions(StringCRC("cell"));
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].owner, StringCRC("ecology"));
}

TEST(DebugToolDescriptor, UnregisterSection_DropsItsContributions)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);
    reg.Contribute(StringCRC("cell"), Make("w", ContributionKind::kOverlay, "o"));

    EXPECT_TRUE(reg.Unregister(StringCRC("cell")));
    EXPECT_TRUE(reg.GetContributions(StringCRC("cell")).empty());

    // Re-registering the section starts with no contributions.
    reg.Register(cell);
    EXPECT_TRUE(reg.GetContributions(StringCRC("cell")).empty());
    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("w", ContributionKind::kOverlay, "o")));
}

TEST(DebugToolDescriptor, VisitDescriptors_RegistrationOrder)
{
    DebugSectionRegistry reg;
    reg.RegisterDescriptor(MakeDescriptor("c"));
    reg.RegisterDescriptor(MakeDescriptor("a"));
    reg.RegisterDescriptor(MakeDescriptor("b"));

    std::vector<StringCRC> seen;
    reg.VisitDescriptors([&](const ToolDescriptor& d) { seen.push_back(d.system); });
    ASSERT_EQ(seen.size(), 3u);
    EXPECT_EQ(seen[0], StringCRC("c"));
    EXPECT_EQ(seen[1], StringCRC("a"));
    EXPECT_EQ(seen[2], StringCRC("b"));
}

TEST(DebugToolDescriptor, VisitDescriptors_UnregisterDuringVisit_SkipsRemoved)
{
    DebugSectionRegistry reg;
    reg.RegisterDescriptor(MakeDescriptor("a"));
    reg.RegisterDescriptor(MakeDescriptor("b"));
    reg.RegisterDescriptor(MakeDescriptor("c"));

    std::vector<StringCRC> seen;
    reg.VisitDescriptors([&](const ToolDescriptor& d) {
        seen.push_back(d.system);
        if (d.system == StringCRC("a"))
        {
            reg.UnregisterDescriptor(StringCRC("a"));
            reg.UnregisterDescriptor(StringCRC("b"));
        }
    });

    ASSERT_EQ(seen.size(), 2u);
    EXPECT_EQ(seen[0], StringCRC("a"));
    EXPECT_EQ(seen[1], StringCRC("c"));
    EXPECT_EQ(reg.GetDescriptorCount(), 1);
}

TEST(DebugToolDescriptor, ManyContributions_AllKeptInOrder)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);

    const int kCount = 150;
    for (int i = 0; i < kCount; ++i)
    {
        const std::string owner = (i % 2 == 0) ? "even" : "odd";
        const std::string id = "item" + std::to_string(i);
        EXPECT_TRUE(reg.Contribute(StringCRC("cell"),
            Make(owner.c_str(), (i % 3 == 0) ? ContributionKind::kOverlay : ContributionKind::kCellRow, id.c_str())));
    }

    const auto& list = reg.GetContributions(StringCRC("cell"));
    ASSERT_EQ(list.size(), static_cast<size_t>(kCount));
    for (int i = 0; i < kCount; ++i)
    {
        const std::string id = "item" + std::to_string(i);
        EXPECT_EQ(list[i].id, StringCRC(id.c_str()));
    }

    EXPECT_EQ(reg.RemoveContributions(StringCRC("even")), kCount / 2);
    EXPECT_EQ(reg.GetContributions(StringCRC("cell")).size(), static_cast<size_t>(kCount / 2));
}

TEST(DebugToolDescriptor, Clear_ResetsDescriptorsAndContributions)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);
    reg.RegisterDescriptor(MakeDescriptor("w"));
    reg.Contribute(StringCRC("cell"), Make("w", ContributionKind::kOverlay, "o"));

    reg.Clear();
    EXPECT_EQ(reg.GetDescriptorCount(), 0);
    EXPECT_EQ(reg.FindDescriptor(StringCRC("w")), nullptr);
    EXPECT_TRUE(reg.GetContributions(StringCRC("cell")).empty());
    int visits = 0;
    reg.VisitDescriptors([&](const ToolDescriptor&) { ++visits; });
    EXPECT_EQ(visits, 0);
}

// ---- Exhaustive pass: edge cases ----

TEST(DebugToolDescriptor, TwoOwners_RemovedIndependently_OrderPreserved)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);
    reg.Contribute(StringCRC("cell"), Make("a", ContributionKind::kOverlay, "a1"));
    reg.Contribute(StringCRC("cell"), Make("b", ContributionKind::kOverlay, "b1"));
    reg.Contribute(StringCRC("cell"), Make("a", ContributionKind::kCellRow, "a2"));
    reg.Contribute(StringCRC("cell"), Make("b", ContributionKind::kCellRow, "b2"));
    reg.Contribute(StringCRC("cell"), Make("a", ContributionKind::kOverlay, "a3"));

    EXPECT_EQ(reg.RemoveContributions(StringCRC("a")), 3);
    auto list = reg.GetContributions(StringCRC("cell"));
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].id, StringCRC("b1"));
    EXPECT_EQ(list[1].id, StringCRC("b2"));

    EXPECT_EQ(reg.RemoveContributions(StringCRC("b")), 2);
    EXPECT_TRUE(reg.GetContributions(StringCRC("cell")).empty());
}

TEST(DebugToolDescriptor, RemoveContributions_UnknownOwner_ReturnsZeroAndKeepsOthers)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);
    reg.Contribute(StringCRC("cell"), Make("w", ContributionKind::kOverlay, "o"));
    EXPECT_EQ(reg.RemoveContributions(StringCRC("stranger")), 0);
    EXPECT_EQ(reg.GetContributions(StringCRC("cell")).size(), 1u);
}

TEST(DebugToolDescriptor, ContributeAfterClear_UnknownSection)
{
    DebugSectionRegistry reg;
    StubSection cell("cell");
    reg.Register(cell);
    reg.Clear();
    EXPECT_FALSE(reg.Contribute(StringCRC("cell"), Make("w", ContributionKind::kOverlay, "o")));
    reg.Register(cell);
    EXPECT_TRUE(reg.Contribute(StringCRC("cell"), Make("w", ContributionKind::kOverlay, "o")));
}

TEST(DebugToolDescriptor, ReRegisterDescriptor_GoesToEndOfOrder)
{
    DebugSectionRegistry reg;
    reg.RegisterDescriptor(MakeDescriptor("a"));
    reg.RegisterDescriptor(MakeDescriptor("b"));
    reg.RegisterDescriptor(MakeDescriptor("c"));
    EXPECT_TRUE(reg.UnregisterDescriptor(StringCRC("a")));
    EXPECT_TRUE(reg.RegisterDescriptor(MakeDescriptor("a")));

    std::vector<StringCRC> seen;
    reg.VisitDescriptors([&](const ToolDescriptor& d) { seen.push_back(d.system); });
    ASSERT_EQ(seen.size(), 3u);
    EXPECT_EQ(seen[0], StringCRC("b"));
    EXPECT_EQ(seen[1], StringCRC("c"));
    EXPECT_EQ(seen[2], StringCRC("a"));
}

TEST(DebugToolDescriptor, RegisterDescriptorDuringVisit_NotVisitedButRegistered)
{
    DebugSectionRegistry reg;
    reg.RegisterDescriptor(MakeDescriptor("a"));
    reg.RegisterDescriptor(MakeDescriptor("b"));

    std::vector<StringCRC> seen;
    reg.VisitDescriptors([&](const ToolDescriptor& d) {
        seen.push_back(d.system);
        reg.RegisterDescriptor(MakeDescriptor("late"));
    });

    // The visit iterates a snapshot of the order: "late" is not visited.
    ASSERT_EQ(seen.size(), 2u);
    EXPECT_EQ(seen[0], StringCRC("a"));
    EXPECT_EQ(seen[1], StringCRC("b"));
    EXPECT_EQ(reg.GetDescriptorCount(), 3);
    EXPECT_NE(reg.FindDescriptor(StringCRC("late")), nullptr);
}

TEST(DebugToolDescriptor, EmptyDescriptor_RegistersAndRoundTrips)
{
    DebugSectionRegistry reg;
    EXPECT_TRUE(reg.RegisterDescriptor(MakeDescriptor("bare")));
    const ToolDescriptor* f = reg.FindDescriptor(StringCRC("bare"));
    ASSERT_NE(f, nullptr);
    EXPECT_TRUE(f->layers.empty());
    EXPECT_TRUE(f->params.empty());
    EXPECT_TRUE(f->commands.empty());
    EXPECT_TRUE(f->metrics.empty());
    EXPECT_TRUE(f->overlays.empty());
    EXPECT_TRUE(f->cellRows.empty());
}

#endif // DIA_DEBUG
