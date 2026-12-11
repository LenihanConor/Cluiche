////////////////////////////////////////////////////////////////////////////////
// Filename: TestDomainStateSnapshot.cpp
// Description: PackDomainStates: whole-domain budget packing of the panel state JSON
//              into a fixed-size DomainStateSnapshot (ACs 3 and 6).
////////////////////////////////////////////////////////////////////////////////
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Console/DomainStateSnapshot.h>
#include <DiaVisualDebugger/Console/DomainStateQuery.h>
#include <DiaVisualDebugger/Console/PanelJson.h>
#include <DiaVisualDebugger/Domain/DebugSectionJson.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ISection.h>
#include <DiaVisualDebugger/Domain/DiaDebugDomainRegistry.h>
#include <DiaVisualDebugger/Domain/IDebugDomain.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <functional>
#include <limits>
#include <memory>
#include <vector>
#include <string>

using namespace Dia::VisualDebugger;
using namespace Dia::VisualDebugger::Console;
using Dia::Core::StringCRC;

namespace
{
	// Drawer-only style: no state of its own beyond a toggle.
	// Payload style: `payloadBytes` of filler text in state.
	class FakeDomain : public IDebugDomain
	{
	public:
		FakeDomain(const char* id, const char* display, size_t payloadBytes, const char* group = "Spatial")
			: mId(id), mDisplay(display), mPayload(payloadBytes, 'x'), mGroup(group) {}

		StringCRC GetDomainId() const override { return mId; }
		const char* GetDisplayName() const override { return mDisplay; }
		const char* GetDescription() const override { return "snapshot test domain"; }
		StringCRC GetGroup() const override { return StringCRC(mGroup); }
		Dia::Core::RGBA GetAccentColour() const override { return Dia::Core::RGBA(0x11, 0x22, 0x33, 255); }
		bool HasWorldDrawers() const override { return mPayload.empty(); }
		void OnCommand(StringCRC, const Json::Value&) override {}
		void GetJSONState(Json::Value& out) override
		{
			out["enabled"] = true;
			if (!mPayload.empty())
			{
				out["blob"] = mPayload;
				out["list"] = Json::Value(Json::arrayValue);
				out["list"].append(1);
				out["list"].append("two \"quoted\"");
			}
		}

	private:
		StringCRC mId;
		const char* mDisplay;
		std::string mPayload;
		const char* mGroup;
	};

	Json::Value ParseSnapshot(const DomainStateSnapshot& s)
	{
		Json::Value v;
		Json::Reader reader;
		EXPECT_TRUE(reader.parse(s.json, s.json + s.jsonBytes, v)) << std::string(s.json, s.jsonBytes).substr(0, 200);
		return v;
	}

	struct DomainStateSnapshotTest : public ::testing::Test
	{
		std::unique_ptr<DomainStateSnapshot> snap = std::make_unique<DomainStateSnapshot>();
		DiaDebugDomainRegistry registry;
	};
}

TEST_F(DomainStateSnapshotTest, Golden_MatchesBuildDomainStatesRoot)
{
	FakeDomain drawer("drawer_id", "Drawer Panel", 0, "Rendering");
	FakeDomain medium("medium_id", "Medium Panel", 500, "Physics");
	FakeDomain large("large_id", "Large Panel", 20000, "AIBehavior");
	FakeDomain unknownGroup("odd_id", "Odd Panel", 10, "NotACanonicalGroup");
	registry.Register(drawer);
	registry.Register(medium);
	registry.Register(large);
	registry.Register(unknownGroup);

	Json::Value expected(Json::objectValue);
	BuildDomainStatesRoot(registry, expected, nullptr);

	const PackResult r = PackDomainStates(registry, nullptr, 4242, *snap);

	EXPECT_EQ(ParseSnapshot(*snap), expected);
	EXPECT_EQ(snap->simFrame, 4242u);
	EXPECT_EQ(snap->domainCount, 4u);
	EXPECT_EQ(snap->flags, 0u);
	EXPECT_FALSE(r.truncated);
	EXPECT_EQ(r.droppedCount, 0u);
	EXPECT_EQ(r.includedCount, 4u);
}

TEST_F(DomainStateSnapshotTest, Compact_NoTrailingNewlineOrWhitespaceBetweenTokens)
{
	FakeDomain a("a_id", "A", 5);
	registry.Register(a);
	PackDomainStates(registry, nullptr, 1, *snap);
	EXPECT_EQ(snap->json[0], '{');
	EXPECT_EQ(snap->json[snap->jsonBytes - 1], '}');
	EXPECT_EQ(std::string(snap->json, snap->jsonBytes).find('\n'), std::string::npos);
	EXPECT_EQ(std::string(snap->json, snap->jsonBytes).find(": "), std::string::npos);
}

TEST_F(DomainStateSnapshotTest, EmptyRegistry_EmptyObject)
{
	const PackResult r = PackDomainStates(registry, nullptr, 7, *snap);
	EXPECT_EQ(std::string(snap->json, snap->jsonBytes), "{}");
	EXPECT_EQ(snap->domainCount, 0u);
	EXPECT_EQ(snap->simFrame, 7u);
	EXPECT_EQ(snap->flags, 0u);
	EXPECT_FALSE(r.truncated);
}

TEST_F(DomainStateSnapshotTest, OverBudget_KeepsWholeDomains_FlagsTruncated)
{
	// Each domain is ~40 KB; 128 KB holds three.
	FakeDomain d0("d0", "D0", 40000);
	FakeDomain d1("d1", "D1", 40000);
	FakeDomain d2("d2", "D2", 40000);
	FakeDomain d3("d3", "D3", 40000);
	FakeDomain d4("d4", "D4", 40000);
	registry.Register(d0);
	registry.Register(d1);
	registry.Register(d2);
	registry.Register(d3);
	registry.Register(d4);

	Json::Value full(Json::objectValue);
	BuildDomainStatesRoot(registry, full, nullptr);

	const PackResult r = PackDomainStates(registry, nullptr, 9, *snap);

	EXPECT_TRUE(r.truncated);
	EXPECT_NE(snap->flags & kSnapshotFlagTruncated, 0u);
	EXPECT_EQ(snap->flags & kSnapshotFlagStaleDomainSkipped, 0u);
	EXPECT_LE(snap->jsonBytes, kMaxSnapshotBytes);
	EXPECT_EQ(r.includedCount + r.droppedCount, 5u);
	EXPECT_GT(r.droppedCount, 0u);
	EXPECT_EQ(snap->domainCount, r.includedCount);

	const Json::Value parsed = ParseSnapshot(*snap);
	EXPECT_EQ(parsed.size(), snap->domainCount);
	for (const std::string& name : parsed.getMemberNames())
		EXPECT_EQ(parsed[name], full[name]) << name;   // whole domains, byte-for-byte equal state
}

TEST_F(DomainStateSnapshotTest, SingleDomainLargerThanBudget_DroppedAndFlagged)
{
	FakeDomain huge("huge", "Huge", kMaxSnapshotBytes + 100);
	FakeDomain small("small", "Small", 10);
	registry.Register(huge);
	registry.Register(small);

	const PackResult r = PackDomainStates(registry, nullptr, 3, *snap);

	EXPECT_TRUE(r.truncated);
	EXPECT_EQ(r.droppedCount, 1u);
	EXPECT_EQ(r.includedCount, 1u);
	const Json::Value parsed = ParseSnapshot(*snap);
	EXPECT_TRUE(parsed.isMember("Small"));
	EXPECT_FALSE(parsed.isMember("Huge"));
}

TEST_F(DomainStateSnapshotTest, OnlyDomainLargerThanBudget_EmptyObjectAndFlagged)
{
	FakeDomain huge("huge", "Huge", kMaxSnapshotBytes + 100);
	registry.Register(huge);
	const PackResult r = PackDomainStates(registry, nullptr, 3, *snap);
	EXPECT_EQ(std::string(snap->json, snap->jsonBytes), "{}");
	EXPECT_EQ(snap->domainCount, 0u);
	EXPECT_NE(snap->flags & kSnapshotFlagTruncated, 0u);
	EXPECT_EQ(r.droppedCount, 1u);
}

TEST_F(DomainStateSnapshotTest, ExactlyAtBudget_Fits_OneByteLess_Drops)
{
	FakeDomain a("a_id", "A", 300);
	registry.Register(a);

	// Measure the exact packed size with the full budget.
	PackDomainStates(registry, nullptr, 1, *snap);
	const uint32_t exact = snap->jsonBytes;

	const PackResult fits = PackDomainStates(registry, nullptr, 1, *snap, exact);
	EXPECT_FALSE(fits.truncated);
	EXPECT_EQ(snap->jsonBytes, exact);
	EXPECT_EQ(snap->domainCount, 1u);
	ParseSnapshot(*snap);

	const PackResult drops = PackDomainStates(registry, nullptr, 1, *snap, exact - 1);
	EXPECT_TRUE(drops.truncated);
	EXPECT_EQ(drops.droppedCount, 1u);
	EXPECT_EQ(std::string(snap->json, snap->jsonBytes), "{}");
}

TEST_F(DomainStateSnapshotTest, RepeatedPack_ResetsPreviousContents)
{
	FakeDomain big("big", "Big", 100000);
	FakeDomain big2("big2", "Big2", 100000);
	registry.Register(big);
	registry.Register(big2);
	PackDomainStates(registry, nullptr, 1, *snap);
	EXPECT_NE(snap->flags & kSnapshotFlagTruncated, 0u);

	DiaDebugDomainRegistry empty;
	PackDomainStates(empty, nullptr, 2, *snap);
	EXPECT_EQ(snap->flags, 0u);
	EXPECT_EQ(snap->domainCount, 0u);
	EXPECT_EQ(std::string(snap->json, snap->jsonBytes), "{}");
}


// ---- Task 7: edge cases -----------------------------------------------------

namespace
{
	// Domain whose state and display name are scripted by the test.
	class ScriptedDomain : public IDebugDomain
	{
	public:
		ScriptedDomain(const char* id, const char* display, std::function<void(Json::Value&)> fill)
			: mId(id), mDisplay(display), mFill(std::move(fill)) {}
		StringCRC GetDomainId() const override { return mId; }
		const char* GetDisplayName() const override { return mDisplay; }
		const char* GetDescription() const override { return "scripted"; }
		StringCRC GetGroup() const override { return StringCRC("Spatial"); }
		Dia::Core::RGBA GetAccentColour() const override { return Dia::Core::RGBA(1, 2, 3, 255); }
		bool HasWorldDrawers() const override { return false; }
		void OnCommand(StringCRC, const Json::Value&) override {}
		void GetJSONState(Json::Value& out) override { mFill(out); }
	private:
		StringCRC mId;
		const char* mDisplay;
		std::function<void(Json::Value&)> mFill;
	};
}

// A domain that emits NaN/Infinity must not make the whole snapshot unparseable.
TEST_F(DomainStateSnapshotTest, NonFiniteNumbers_SnapshotStillParsesAndOtherDomainsSurvive)
{
	ScriptedDomain bad("bad", "Bad", [](Json::Value& o)
	{
		o["nan"] = std::numeric_limits<double>::quiet_NaN();
		o["inf"] = std::numeric_limits<double>::infinity();
		o["ninf"] = -std::numeric_limits<double>::infinity();
	});
	FakeDomain good("good", "Good", 10);
	registry.Register(bad);
	registry.Register(good);
	PackDomainStates(registry, nullptr, 1, *snap);

	Json::Value parsed;
	Json::Reader reader;
	ASSERT_TRUE(reader.parse(snap->json, snap->json + snap->jsonBytes, parsed))
		<< std::string(snap->json, snap->jsonBytes);
	EXPECT_TRUE(parsed.isMember("Good"));
	ASSERT_TRUE(parsed.isMember("Bad"));
	EXPECT_TRUE(parsed["Bad"]["nan"].isNull());
	EXPECT_TRUE(parsed["Bad"]["inf"].isNull());
}

// Display names that need JSON escaping round-trip, and are queryable by their exact text.
TEST_F(DomainStateSnapshotTest, DisplayNameNeedingEscapes_RoundTrips)
{
	const char* names[] = { "Say \"hi\"", "back\slash", "tab\there", "caf\xc3\xa9", "new\nline" };
	std::vector<std::unique_ptr<FakeDomain>> domains;
	for (int i = 0; i < 5; ++i)
	{
		domains.push_back(std::make_unique<FakeDomain>(("esc" + std::to_string(i)).c_str(), names[i], 5));
		registry.Register(*domains.back());
	}
	PackDomainStates(registry, nullptr, 1, *snap);
	const Json::Value parsed = ParseSnapshot(*snap);
	for (const char* n : names)
	{
		ASSERT_TRUE(parsed.isMember(n)) << n;
		EXPECT_EQ(parsed[n]["_displayName"].asString(), n);
	}
}

// Two domains with the same display name: both are packed (and counted); the parser keeps one.
TEST_F(DomainStateSnapshotTest, DuplicateDisplayNames_BothPackedCountedTwice)
{
	FakeDomain a("dup_a", "Same", 5), b("dup_b", "Same", 5);
	registry.Register(a);
	registry.Register(b);
	const PackResult r = PackDomainStates(registry, nullptr, 1, *snap);
	EXPECT_EQ(r.includedCount, 2u);
	EXPECT_EQ(snap->domainCount, 2u);
	Json::Value parsed;
	Json::Reader reader;
	EXPECT_TRUE(reader.parse(snap->json, snap->json + snap->jsonBytes, parsed));
}

TEST_F(DomainStateSnapshotTest, NullDisplayName_SkippedNotCountedNotDropped)
{
	ScriptedDomain nameless("nameless", nullptr, [](Json::Value& o) { o["x"] = 1; });
	FakeDomain ok("ok", "Ok", 5);
	registry.Register(nameless);
	registry.Register(ok);
	const PackResult r = PackDomainStates(registry, nullptr, 1, *snap);
	EXPECT_EQ(r.includedCount, 1u);
	EXPECT_EQ(r.droppedCount, 0u);
	EXPECT_FALSE(r.truncated);
	EXPECT_EQ(snap->flags, 0u);
}

TEST_F(DomainStateSnapshotTest, TinyBudgets_NeverWritePastBudget)
{
	FakeDomain a("a", "A", 5);
	registry.Register(a);
	for (uint32_t budget : { 0u, 1u, 2u, 3u })
	{
		snap->json[0] = 'Z';
		const PackResult r = PackDomainStates(registry, nullptr, 1, *snap, budget);
		EXPECT_LE(snap->jsonBytes, budget) << budget;
		EXPECT_EQ(r.includedCount, 0u) << budget;
		EXPECT_TRUE(r.truncated) << budget;
		if (budget >= 2) { EXPECT_EQ(std::string(snap->json, snap->jsonBytes), "{}"); }
	}
}

TEST_F(DomainStateSnapshotTest, BudgetAboveBufferIsClamped)
{
	FakeDomain huge("huge", "Huge", kMaxSnapshotBytes + 100);
	registry.Register(huge);
	const PackResult r = PackDomainStates(registry, nullptr, 1, *snap, kMaxSnapshotBytes * 4);
	EXPECT_TRUE(r.truncated);
	EXPECT_LE(snap->jsonBytes, kMaxSnapshotBytes);
}

// Payload that fills the buffer exactly: no terminating NUL is written, bytes stay in bounds.
TEST_F(DomainStateSnapshotTest, FillsBufferExactly_NoOverrunAndParses)
{
	FakeDomain probe("p", "P", 1000);
	registry.Register(probe);
	PackDomainStates(registry, nullptr, 1, *snap);
	const uint32_t base = snap->jsonBytes;   // size at 1000 filler bytes; filler adds 1:1
	DiaDebugDomainRegistry r2;
	FakeDomain exact("p", "P", 1000 + (kMaxSnapshotBytes - base));
	r2.Register(exact);
	const PackResult r = PackDomainStates(r2, nullptr, 1, *snap);
	EXPECT_FALSE(r.truncated);
	EXPECT_EQ(snap->jsonBytes, kMaxSnapshotBytes);
	ParseSnapshot(*snap);
}

// Non-object state (a domain that replaces `out` with an array) must not take down the Sim thread.
TEST_F(DomainStateSnapshotTest, DomainReplacingStateWithNonObject_DoesNotCrash)
{
	ScriptedDomain odd("odd", "Odd", [](Json::Value& o) { o = Json::Value(Json::arrayValue); o.append(1); });
	FakeDomain ok("ok", "Ok", 5);
	registry.Register(odd);
	registry.Register(ok);
	EXPECT_NO_THROW(PackDomainStates(registry, nullptr, 1, *snap));
	const Json::Value parsed = ParseSnapshot(*snap);
	EXPECT_TRUE(parsed.isMember("Ok"));
}


// ---- Perf live control: skip predicate (paused domains) ----
namespace
{
	struct SkipCtx { uint32_t crc = 0; uint32_t calls = 0; };
	bool SkipByCrc(void* ctx, StringCRC id)
	{
		SkipCtx* c = static_cast<SkipCtx*>(ctx);
		++c->calls;
		return id.Value() == c->crc;
	}
}

TEST_F(DomainStateSnapshotTest, SkipPredicate_ExcludesNamedDomain)
{
	FakeDomain a("skip_a", "Alpha", 10), b("skip_b", "Beta", 10);
	registry.Register(a);
	registry.Register(b);
	SkipCtx ctx; ctx.crc = StringCRC("skip_a").Value();

	const PackResult r = PackDomainStates(registry, nullptr, 3, *snap, kMaxSnapshotBytes, &SkipByCrc, &ctx);

	EXPECT_EQ(1u, snap->domainCount);
	EXPECT_EQ(1u, r.includedCount);
	EXPECT_EQ(0u, r.droppedCount);
	EXPECT_FALSE(r.truncated);
	const Json::Value parsed = ParseSnapshot(*snap);
	EXPECT_FALSE(parsed.isMember("Alpha"));
	EXPECT_TRUE(parsed.isMember("Beta"));
}

TEST_F(DomainStateSnapshotTest, SkipPredicate_NullMeansNothingSkipped)
{
	FakeDomain a("skip_a", "Alpha", 10), b("skip_b", "Beta", 10);
	registry.Register(a);
	registry.Register(b);
	const PackResult r = PackDomainStates(registry, nullptr, 3, *snap, kMaxSnapshotBytes, nullptr, nullptr);
	EXPECT_EQ(2u, r.includedCount);
	EXPECT_EQ(2u, snap->domainCount);
}

TEST_F(DomainStateSnapshotTest, SkipPredicate_UnpauseRestoresDomain)
{
	FakeDomain a("skip_a", "Alpha", 10), b("skip_b", "Beta", 10);
	registry.Register(a);
	registry.Register(b);
	SkipCtx ctx; ctx.crc = StringCRC("skip_a").Value();
	PackDomainStates(registry, nullptr, 1, *snap, kMaxSnapshotBytes, &SkipByCrc, &ctx);
	EXPECT_EQ(1u, snap->domainCount);

	ctx.crc = 0;   // resumed
	PackDomainStates(registry, nullptr, 2, *snap, kMaxSnapshotBytes, &SkipByCrc, &ctx);
	EXPECT_EQ(2u, snap->domainCount);
	EXPECT_TRUE(ParseSnapshot(*snap).isMember("Alpha"));
}

TEST_F(DomainStateSnapshotTest, SkipPredicate_SkippedDomainDoesNotConsumeBudgetOrTruncate)
{
	FakeDomain big("skip_big", "Big", 20000), small("skip_small", "Small", 10);
	registry.Register(big);
	registry.Register(small);
	SkipCtx ctx; ctx.crc = StringCRC("skip_big").Value();
	const PackResult r = PackDomainStates(registry, nullptr, 1, *snap, 1000, &SkipByCrc, &ctx);
	EXPECT_FALSE(r.truncated);
	EXPECT_EQ(0u, r.droppedCount);
	EXPECT_EQ(1u, r.includedCount);
}

namespace
{
	class FakeSection : public ISection
	{
	public:
		explicit FakeSection(const char* id) : mId(id) {}
		StringCRC GetId() const override { return mId; }
		const char* GetDisplayName() const override { return "Fake Section"; }
		void GetJSONState(Json::Value&) override {}
		void OnCommand(StringCRC, const Json::Value&) override {}
	private:
		const char* mId;
	};

	class AllResolved : public IToolRefResolver
	{
	public:
		bool IsResolved(ToolRefKind, StringCRC) const override { return true; }
	};

	struct DomainStateSectionsTest : public DomainStateSnapshotTest
	{
		DebugSectionRegistry sections;
		FakeSection world{ "world" };
		AllResolved resolver;
		DomainStateSectionsTest() { sections.Register(world); }

		Json::Value ParseSections() const
		{
			const char* data = nullptr; uint32_t bytes = 0;
			EXPECT_TRUE(ReadSnapshotSections(*snap, data, bytes));
			Json::Value v; Json::Reader reader;
			EXPECT_TRUE(reader.parse(data, data + bytes, v));
			return v;
		}
	};
}

TEST_F(DomainStateSectionsTest, NullRegistry_OutputIdenticalToSectionlessPack)
{
	FakeDomain a("sec_a", "Alpha", 20);
	registry.Register(a);
	PackDomainStates(registry, nullptr, 3, *snap);
	const std::string before(snap->json, snap->jsonBytes);
	const uint32_t flags = snap->flags;

	auto other = std::make_unique<DomainStateSnapshot>();
	PackDomainStates(registry, nullptr, 3, *other, kMaxSnapshotBytes, nullptr, nullptr, nullptr, &resolver);
	EXPECT_EQ(before, std::string(other->json, other->jsonBytes));
	EXPECT_EQ(flags, other->flags);
	EXPECT_EQ(0u, other->sectionsOffset);
	EXPECT_EQ(0u, other->sectionsBytes);
}

TEST_F(DomainStateSectionsTest, SectionsAndDomainsPackedTogether)
{
	FakeDomain a("sec_a", "Alpha", 20);
	registry.Register(a);
	const PackResult r = PackDomainStates(registry, nullptr, 3, *snap, kMaxSnapshotBytes, nullptr, nullptr, &sections, &resolver);
	EXPECT_FALSE(r.truncated);
	EXPECT_EQ(1u, snap->domainCount);
	EXPECT_EQ(0u, snap->flags);
	EXPECT_GT(snap->sectionsBytes, 0u);
	EXPECT_EQ(snap->jsonBytes, snap->sectionsOffset);
	const Json::Value block = ParseSections();
	ASSERT_TRUE(block["sections"].isArray());
	ASSERT_EQ(1u, block["sections"].size());
	EXPECT_TRUE(block["descriptors"].isArray());
}

TEST_F(DomainStateSectionsTest, DomainJsonStillParsesWithParseDomainStateSnapshot)
{
	FakeDomain a("sec_a", "Alpha", 20);
	registry.Register(a);
	PackDomainStates(registry, nullptr, 3, *snap, kMaxSnapshotBytes, nullptr, nullptr, &sections, &resolver);
	Json::Value root;
	ASSERT_TRUE(ParseDomainStateSnapshot(*snap, root));
	EXPECT_TRUE(root.isMember("Alpha"));
	EXPECT_EQ(3u, root["simFrame"].asUInt64());
	EXPECT_FALSE(root.isMember("sections"));
}

TEST_F(DomainStateSectionsTest, OverBudgetSections_DroppedFlaggedDomainsStillPacked)
{
	FakeDomain a("sec_a", "Alpha", 20);
	registry.Register(a);
	ASSERT_TRUE(sections.Contribute(StringCRC("world"), SectionContribution{ StringCRC("o"), ContributionKind::kOverlay, StringCRC("ov"), std::string(3000, 'L') }));
	const PackResult r = PackDomainStates(registry, nullptr, 3, *snap, 1000, nullptr, nullptr, &sections, &resolver);
	EXPECT_TRUE(r.truncated);
	EXPECT_TRUE(r.sectionsDropped);
	EXPECT_NE(0u, snap->flags & kSnapshotFlagSectionsDropped);
	EXPECT_NE(0u, snap->flags & kSnapshotFlagTruncated);
	EXPECT_EQ(0u, snap->sectionsBytes);
	EXPECT_EQ(1u, snap->domainCount);
	EXPECT_TRUE(ParseSnapshot(*snap).isMember("Alpha"));
	const char* d = nullptr; uint32_t b = 0;
	EXPECT_FALSE(ReadSnapshotSections(*snap, d, b));
}

TEST_F(DomainStateSectionsTest, TightBudget_KeepsSectionsDropsDomains)
{
	FakeDomain a("sec_a", "Alpha", 500);
	registry.Register(a);
	// Size the budget to the sections block plus a little, so the domain cannot fit.
	PackDomainStates(registry, nullptr, 3, *snap, kMaxSnapshotBytes, nullptr, nullptr, &sections, &resolver);
	const uint32_t sectionsLen = snap->sectionsBytes;
	ASSERT_GT(sectionsLen, 0u);

	const PackResult r = PackDomainStates(registry, nullptr, 3, *snap, sectionsLen + 100, nullptr, nullptr, &sections, &resolver);
	EXPECT_TRUE(r.truncated);
	EXPECT_FALSE(r.sectionsDropped);
	EXPECT_EQ(0u, r.includedCount);
	EXPECT_EQ(1u, r.droppedCount);
	EXPECT_EQ(0u, snap->flags & kSnapshotFlagSectionsDropped);
	EXPECT_NE(0u, snap->flags & kSnapshotFlagTruncated);
	EXPECT_EQ(sectionsLen, snap->sectionsBytes);
	EXPECT_LE(snap->sectionsOffset + snap->sectionsBytes, sectionsLen + 100);
	EXPECT_EQ(1u, ParseSections()["sections"].size());
}

TEST(ReadSnapshotSectionsTest, RejectsAbsentAndOutOfRange)
{
	auto s = std::make_unique<DomainStateSnapshot>();
	const char* data = nullptr; uint32_t bytes = 0;
	EXPECT_FALSE(ReadSnapshotSections(*s, data, bytes));          // no sections

	s->sectionsOffset = kMaxSnapshotBytes + 1; s->sectionsBytes = 1;
	EXPECT_FALSE(ReadSnapshotSections(*s, data, bytes));          // offset out of range

	s->sectionsOffset = 100; s->sectionsBytes = kMaxSnapshotBytes;
	EXPECT_FALSE(ReadSnapshotSections(*s, data, bytes));          // length overruns

	s->sectionsOffset = 0xFFFFFFF0u; s->sectionsBytes = 0x20;
	EXPECT_FALSE(ReadSnapshotSections(*s, data, bytes));          // overflow-prone sum

	s->sectionsOffset = kMaxSnapshotBytes - 4; s->sectionsBytes = 4;
	EXPECT_TRUE(ReadSnapshotSections(*s, data, bytes));           // exactly at the end
	EXPECT_EQ(4u, bytes);
	EXPECT_EQ(s->json + kMaxSnapshotBytes - 4, data);
}

#endif // DIA_DEBUG
