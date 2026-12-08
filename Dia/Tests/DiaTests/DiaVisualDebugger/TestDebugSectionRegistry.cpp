////////////////////////////////////////////////////////////////////////////////
// Filename: TestDebugSectionRegistry.cpp
// Description: Unit tests for DebugSectionRegistry (AC 1, 2, 5, 11).
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ISection.h>
#include <DiaVisualDebugger/Domain/CardDescriptor.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <initializer_list>
#include <string>
#include <vector>

namespace
{
    using Dia::Core::StringCRC;
    using Dia::VisualDebugger::DebugSectionRegistry;
    using Dia::VisualDebugger::ISection;
    using Dia::Observation::Health::HealthStatus;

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

    std::vector<StringCRC> Order(const DebugSectionRegistry& r)
    {
        std::vector<StringCRC> ids;
        r.VisitAll([&](ISection& s) { ids.push_back(s.GetId()); });
        return ids;
    }
}

TEST(DebugSectionRegistry, Register_Find_ReturnsIt)
{
    DebugSectionRegistry reg;
    StubSection world("world");
    EXPECT_TRUE(reg.Register(world));
    EXPECT_EQ(reg.Find(StringCRC("world")), &world);
    EXPECT_EQ(reg.GetCount(), 1);
}

TEST(DebugSectionRegistry, Find_Unknown_ReturnsNull)
{
    DebugSectionRegistry reg;
    EXPECT_EQ(reg.Find(StringCRC("nope")), nullptr);
}

TEST(DebugSectionRegistry, Empty_VisitAllDoesNothing)
{
    DebugSectionRegistry reg;
    int visits = 0;
    reg.VisitAll([&](ISection&) { ++visits; });
    EXPECT_EQ(visits, 0);
    EXPECT_EQ(reg.GetCount(), 0);
}

TEST(DebugSectionRegistry, VisitAll_StableRegistrationOrder)
{
    DebugSectionRegistry reg;
    StubSection a("a"), b("b"), c("c");
    reg.Register(c);
    reg.Register(a);
    reg.Register(b);
    const auto ids = Order(reg);
    ASSERT_EQ(ids.size(), 3u);
    EXPECT_EQ(ids[0], StringCRC("c"));
    EXPECT_EQ(ids[1], StringCRC("a"));
    EXPECT_EQ(ids[2], StringCRC("b"));
}

TEST(DebugSectionRegistry, Order_AcrossUnregisterAndReregister)
{
    DebugSectionRegistry reg;
    StubSection a("a"), b("b"), c("c");
    reg.Register(a);
    reg.Register(b);
    reg.Register(c);
    EXPECT_TRUE(reg.Unregister(StringCRC("b")));
    auto ids = Order(reg);
    ASSERT_EQ(ids.size(), 2u);
    EXPECT_EQ(ids[0], StringCRC("a"));
    EXPECT_EQ(ids[1], StringCRC("c"));

    EXPECT_TRUE(reg.Register(b));
    ids = Order(reg);
    ASSERT_EQ(ids.size(), 3u);
    EXPECT_EQ(ids[0], StringCRC("a"));
    EXPECT_EQ(ids[1], StringCRC("c"));
    EXPECT_EQ(ids[2], StringCRC("b"));
}

TEST(DebugSectionRegistry, Duplicate_Rejected_FirstKept_CountUnchanged)
{
    DebugSectionRegistry reg;
    StubSection first("clock"), second("clock");
    EXPECT_TRUE(reg.Register(first));
    EXPECT_FALSE(reg.Register(second));
    EXPECT_EQ(reg.Find(StringCRC("clock")), &first);
    EXPECT_EQ(reg.GetCount(), 1);
    EXPECT_EQ(Order(reg).size(), 1u);
}

TEST(DebugSectionRegistry, Unregister_Unknown_ReturnsFalse)
{
    DebugSectionRegistry reg;
    EXPECT_FALSE(reg.Unregister(StringCRC("ghost")));
    EXPECT_EQ(reg.GetCount(), 0);
}

TEST(DebugSectionRegistry, Unregister_RemovesFromFind)
{
    DebugSectionRegistry reg;
    StubSection a("a");
    reg.Register(a);
    EXPECT_TRUE(reg.Unregister(StringCRC("a")));
    EXPECT_EQ(reg.Find(StringCRC("a")), nullptr);
    EXPECT_FALSE(reg.Unregister(StringCRC("a")));
}

TEST(DebugSectionRegistry, UnregisterDuringVisit_IsSafe)
{
    DebugSectionRegistry reg;
    StubSection a("a"), b("b"), c("c");
    reg.Register(a);
    reg.Register(b);
    reg.Register(c);

    std::vector<StringCRC> visited;
    reg.VisitAll([&](ISection& s)
    {
        visited.push_back(s.GetId());
        reg.Unregister(StringCRC("b"));   // removes a later entry and, on b, itself
    });

    // b was unregistered before it was reached, so it is skipped.
    ASSERT_EQ(visited.size(), 2u);
    EXPECT_EQ(visited[0], StringCRC("a"));
    EXPECT_EQ(visited[1], StringCRC("c"));
    EXPECT_EQ(reg.GetCount(), 2);
}

TEST(DebugSectionRegistry, UnregisterSelfDuringVisit_IsSafe)
{
    DebugSectionRegistry reg;
    StubSection a("a"), b("b");
    reg.Register(a);
    reg.Register(b);

    int visits = 0;
    reg.VisitAll([&](ISection& s)
    {
        ++visits;
        reg.Unregister(s.GetId());
    });
    EXPECT_EQ(visits, 2);
    EXPECT_EQ(reg.GetCount(), 0);
}

TEST(DebugSectionRegistry, Clear_EmptiesRegistry)
{
    DebugSectionRegistry reg;
    StubSection a("a"), b("b");
    reg.Register(a);
    reg.Register(b);
    reg.Clear();
    EXPECT_EQ(reg.GetCount(), 0);
    EXPECT_EQ(reg.Find(StringCRC("a")), nullptr);
    EXPECT_TRUE(Order(reg).empty());
    EXPECT_TRUE(reg.Register(a));
}

TEST(DebugSectionRegistry, ManySections_150)
{
    DebugSectionRegistry reg;
    std::vector<std::string> names;
    names.reserve(150);
    for (int i = 0; i < 150; ++i) { names.push_back("section_" + std::to_string(i)); }
    std::vector<StubSection> sections;
    sections.reserve(150);
    for (const auto& n : names) { sections.emplace_back(n.c_str()); }

    for (auto& s : sections) { EXPECT_TRUE(reg.Register(s)); }
    EXPECT_EQ(reg.GetCount(), 150);

    const auto ids = Order(reg);
    ASSERT_EQ(ids.size(), 150u);
    for (int i = 0; i < 150; ++i)
    {
        EXPECT_EQ(ids[i], sections[i].GetId());
        EXPECT_EQ(reg.Find(sections[i].GetId()), &sections[i]);
    }
}

TEST(DebugSectionRegistry, Health_OK_WhenNoDuplicates)
{
    DebugSectionRegistry reg;
    StubSection a("a");
    reg.Register(a);
    const auto h = reg.Report();
    EXPECT_EQ(h.status, HealthStatus::kOK);
    EXPECT_EQ(h.warnings, 0u);
    EXPECT_EQ(h.errors, 0u);
}

TEST(DebugSectionRegistry, Health_Degraded_AfterDuplicate)
{
    DebugSectionRegistry reg;
    StubSection a("a"), a2("a");
    reg.Register(a);
    reg.Register(a2);
    reg.Register(a2);
    const auto h = reg.Report();
    EXPECT_EQ(h.status, HealthStatus::kDegraded);
    EXPECT_EQ(h.warnings, 2u);
    EXPECT_EQ(reg.GetRejectedDuplicateCount(), 2);
}

TEST(DebugSectionRegistry, Health_EmptyRegistry_OK)
{
    DebugSectionRegistry reg;
    EXPECT_EQ(reg.Report().status, HealthStatus::kOK);
}

// ---- Card uses resolution (AC 3, 4, 5) ----

namespace
{
    using Dia::VisualDebugger::CardDescriptor;

    CardDescriptor MakeCard(const char* id, std::initializer_list<const char*> uses)
    {
        CardDescriptor c;
        c.cardId = StringCRC(id);
        for (const char* u : uses) { c.uses.push_back(StringCRC(u)); }
        return c;
    }
}

TEST(DebugSectionResolve, OrderedResolve_FollowsDeclaredOrder)
{
    DebugSectionRegistry reg;
    StubSection a("a"), b("b"), c("c");
    reg.Register(a); reg.Register(b); reg.Register(c);
    const auto r = reg.Resolve(MakeCard("card", {"c", "a", "b"}));
    ASSERT_EQ(r.sections.size(), 3u);
    EXPECT_EQ(r.sections[0], &c);
    EXPECT_EQ(r.sections[1], &a);
    EXPECT_EQ(r.sections[2], &b);
    EXPECT_TRUE(r.missing.empty());
}

TEST(DebugSectionResolve, SharedSection_SamePointerInTwoCards)
{
    DebugSectionRegistry reg;
    StubSection clock("clock");
    reg.Register(clock);
    const auto r1 = reg.Resolve(MakeCard("c1", {"clock"}));
    const auto r2 = reg.Resolve(MakeCard("c2", {"clock"}));
    ASSERT_EQ(r1.sections.size(), 1u);
    ASSERT_EQ(r2.sections.size(), 1u);
    EXPECT_EQ(r1.sections[0], r2.sections[0]);
}

TEST(DebugSectionResolve, Missing_ReportedAndCardStillResolves)
{
    DebugSectionRegistry reg;
    StubSection a("a"), c("c");
    reg.Register(a); reg.Register(c);
    const auto r = reg.Resolve(MakeCard("card", {"a", "gone", "c", "gone2"}));
    ASSERT_EQ(r.sections.size(), 2u);
    EXPECT_EQ(r.sections[0], &a);
    EXPECT_EQ(r.sections[1], &c);
    ASSERT_EQ(r.missing.size(), 2u);
    EXPECT_EQ(r.missing[0], StringCRC("gone"));
    EXPECT_EQ(r.missing[1], StringCRC("gone2"));
    EXPECT_EQ(reg.Report().status, HealthStatus::kDegraded);
    EXPECT_EQ(reg.Report().warnings, 2u);
}

TEST(DebugSectionResolve, UnregisterThenResolve_FlagsMissing)
{
    DebugSectionRegistry reg;
    StubSection a("a");
    reg.Register(a);
    const auto card = MakeCard("card", {"a"});
    EXPECT_TRUE(reg.Resolve(card).missing.empty());
    reg.Unregister(StringCRC("a"));
    const auto r = reg.Resolve(card);
    EXPECT_TRUE(r.sections.empty());
    ASSERT_EQ(r.missing.size(), 1u);
    EXPECT_EQ(r.missing[0], StringCRC("a"));
}

TEST(DebugSectionResolve, ReRegister_ClearsMissing)
{
    DebugSectionRegistry reg;
    StubSection a("a");
    const auto card = MakeCard("card", {"a"});
    EXPECT_EQ(reg.Resolve(card).missing.size(), 1u);
    EXPECT_EQ(reg.Report().warnings, 1u);
    reg.Register(a);
    EXPECT_EQ(reg.Report().warnings, 0u);
    EXPECT_EQ(reg.Report().status, HealthStatus::kOK);
    const auto r = reg.Resolve(card);
    EXPECT_TRUE(r.missing.empty());
    ASSERT_EQ(r.sections.size(), 1u);
    EXPECT_EQ(r.sections[0], &a);
}

TEST(DebugSectionResolve, DisappearedSection_ReportedAgain)
{
    DebugSectionRegistry reg;
    StubSection a("a");
    const auto card = MakeCard("card", {"a"});
    reg.Resolve(card);                       // missing, reported
    reg.Register(a);                         // clears
    reg.Unregister(StringCRC("a"));          // clears (nothing reported)
    EXPECT_EQ(reg.Report().warnings, 0u);
    reg.Resolve(card);                       // reported again
    EXPECT_EQ(reg.Report().warnings, 1u);
}

TEST(DebugSectionResolve, RepeatedIdInUses_ResolvedOnce)
{
    DebugSectionRegistry reg;
    StubSection a("a");
    reg.Register(a);
    const auto r = reg.Resolve(MakeCard("card", {"a", "x", "a", "x"}));
    ASSERT_EQ(r.sections.size(), 1u);
    ASSERT_EQ(r.missing.size(), 1u);
    EXPECT_EQ(r.missing[0], StringCRC("x"));
}

TEST(DebugSectionResolve, EmptyUses_EmptyResult)
{
    DebugSectionRegistry reg;
    StubSection a("a");
    reg.Register(a);
    const auto r = reg.Resolve(MakeCard("card", {}));
    EXPECT_TRUE(r.sections.empty());
    EXPECT_TRUE(r.missing.empty());
    EXPECT_EQ(reg.Report().status, HealthStatus::kOK);
}

TEST(DebugSectionResolve, UnknownCardId_Irrelevant)
{
    DebugSectionRegistry reg;
    StubSection a("a");
    reg.Register(a);
    const auto r = reg.Resolve(MakeCard("never_registered_card", {"a"}));
    ASSERT_EQ(r.sections.size(), 1u);
    EXPECT_EQ(r.sections[0], &a);
}

TEST(DebugSectionResolve, RepeatedResolve_DoesNotGrowReportedSet)
{
    DebugSectionRegistry reg;
    const auto card = MakeCard("card", {"m1", "m2"});
    for (int i = 0; i < 50; ++i) { reg.Resolve(card); }
    EXPECT_EQ(reg.Report().warnings, 2u);
    // Same missing id from a different card is a distinct pair.
    reg.Resolve(MakeCard("other", {"m1"}));
    EXPECT_EQ(reg.Report().warnings, 3u);
}

TEST(DebugSectionResolve, Clear_ResetsReportedMissing)
{
    DebugSectionRegistry reg;
    reg.Resolve(MakeCard("card", {"m1"}));
    EXPECT_EQ(reg.Report().warnings, 1u);
    reg.Clear();
    EXPECT_EQ(reg.Report().warnings, 0u);
    EXPECT_EQ(reg.Report().status, HealthStatus::kOK);
}

TEST(DebugSectionResolve, Health_CombinesDuplicatesAndMissing)
{
    DebugSectionRegistry reg;
    StubSection a("a"), a2("a");
    reg.Register(a);
    reg.Register(a2);
    reg.Resolve(MakeCard("card", {"m"}));
    EXPECT_EQ(reg.Report().warnings, 2u);
    EXPECT_EQ(reg.Report().status, HealthStatus::kDegraded);
}

#endif // DIA_DEBUG
