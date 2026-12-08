////////////////////////////////////////////////////////////////////////////////
// Filename: TestDebugSectionRegistry.cpp
// Description: Unit tests for DebugSectionRegistry (AC 1, 2, 5, 11).
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ISection.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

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

#endif // DIA_DEBUG
