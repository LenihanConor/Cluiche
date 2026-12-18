// A4 Weather Influence Task 2: reject-reason names and InfluenceRules from the shipped sidecar defaults.
#include <gtest/gtest.h>

#include <DiaAttribute/ParamBinding.h>
#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldWeather/Testing/RegistryMapKeys.h>
#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherParameters.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace T = Draoi::HexWorld::Testing;

    std::string ReadShippedSidecar()
    {
        const char* rel = "Draoi/HexWorld/DraoiHexWorldWeather/Testing/Data/weather_parameters.schema.json";
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / rel;
            if (std::filesystem::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "sidecar not found: " << rel;
        return std::string();
    }
}

TEST(WeatherInfluenceNames, EveryRejectReasonHasADistinctNonEmptyName)
{
    std::set<std::string> seen;
    for (uint32_t i = 0; i <= static_cast<uint32_t>(InfluenceRejectReason::ActiveCapReached); ++i)
    {
        const char* name = InfluenceRejectReasonName(static_cast<InfluenceRejectReason>(i));
        ASSERT_NE(name, nullptr) << i;
        EXPECT_GT(std::strlen(name), 0u) << i;
        EXPECT_NE(std::string(name), "Unknown") << i;
        EXPECT_TRUE(seen.insert(name).second) << "duplicate name " << name;
    }
    EXPECT_EQ(seen.size(), 11u);
}

TEST(WeatherInfluenceRules, ShippedSidecarDefaultsMatchTheGddLiterals)
{
    const std::string text = ReadShippedSidecar();
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    static const Weather::Testing::RegistryMapKeySource keys(reg);

    Dia::Attribute::ParameterFile file;
    Dia::Attribute::ParamError err;
    ASSERT_TRUE(file.Load(text.c_str(), "weather_parameters", &keys, err));
    Dia::Attribute::ParamBinding<WeatherParameters> binding;
    Dia::Attribute::BindingReport report;
    BindWeatherParameters(binding, reg.Count());
    ASSERT_TRUE(binding.Resolve(file.Schema(), report));
    WeatherParameters params;
    binding.Snapshot(file.Values(), params);

    const InfluenceRules r = RulesFrom(params);
    EXPECT_FLOAT_EQ(r.maxStrength, 1.0f);
    EXPECT_EQ(r.maxLifetimeWeeks, 13u);
    EXPECT_EQ(r.maxActive, 64u);
    EXPECT_FLOAT_EQ(r.maxDeltaPressure, 0.3f);
    EXPECT_FLOAT_EQ(r.maxDeltaMoisture, 0.3f);
    EXPECT_FLOAT_EQ(r.maxDeltaTemperature, 0.15f);
    EXPECT_FLOAT_EQ(r.capWater, 1.0f);
    EXPECT_EQ(r.maxRadius, 32u);
    EXPECT_EQ(r.maxSetCells, 8192u);
    EXPECT_FLOAT_EQ(r.groundWaterFactor, 0.05f);
    EXPECT_FLOAT_EQ(r.pressureAnomalyMax, 0.5f);
}

// ---------------------------------------------------------------------------------------------------------------
// Task 3: InfluenceBook (Add validation, Remove, caps, Latch, Age, snapshot)
// ---------------------------------------------------------------------------------------------------------------
namespace
{
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Core::Containers::DynamicArray;
    using Draoi::HexWorld::Weather::InfluenceBook;

    constexpr uint32_t kCells = 1000;

    struct BookFixture
    {
        InfluenceBook          book;
        InfluenceKindCatalogue cat;
        InfluenceRules         rules = WT::DefaultTestRules();
        bool                   ready = true;

        BookFixture() { EXPECT_TRUE(WT::BuildFixtureCatalogue(cat)); }

        InfluenceResult Add(const InfluenceDesc& d, uint32_t day = 10) { return book.Add(d, day, rules, cat, kCells, ready); }
        InfluenceResult AddCircle(const char* kind = "storm", uint16_t life = 4) { return Add(WT::MakeCircleDesc(kind, 5, 2, 0.5f, life)); }

        uint32_t ListCount() const { DynamicArray<InfluenceInfo> l(300); book.List(l); return l.Size(); }
    };

    InfluenceInfo InfoOf(const InfluenceBook& b, InfluenceId id)
    {
        DynamicArray<InfluenceInfo> l(300);
        b.List(l);
        for (uint32_t i = 0; i < l.Size(); ++i) { if (l[i].id == id) { return l[i]; } }
        ADD_FAILURE() << "id not listed: " << id;
        return InfluenceInfo();
    }

    bool IsListed(const InfluenceBook& b, InfluenceId id)
    {
        DynamicArray<InfluenceInfo> l(300);
        b.List(l);
        for (uint32_t i = 0; i < l.Size(); ++i) { if (l[i].id == id) { return true; } }
        return false;
    }

    // Rejection leaves count and revision unchanged and returns id 0.
    void ExpectReject(BookFixture& f, const InfluenceDesc& d, InfluenceRejectReason reason)
    {
        const uint32_t count = f.book.Count();
        const uint32_t rev = f.book.Revision();
        const InfluenceResult r = f.Add(d);
        EXPECT_FALSE(r.Ok());
        EXPECT_EQ(r.reason, reason) << InfluenceRejectReasonName(r.reason);
        EXPECT_EQ(r.id, 0u);
        EXPECT_EQ(f.book.Count(), count);
        EXPECT_EQ(f.book.Revision(), rev);
    }
}

TEST(WeatherInfluenceBookAdd, IdsStartAtOneAndIncrease)
{
    BookFixture f;
    const InfluenceResult a = f.AddCircle();
    const InfluenceResult b = f.AddCircle("warmer");
    EXPECT_TRUE(a.Ok());
    EXPECT_EQ(a.id, 1u);
    EXPECT_EQ(b.id, 2u);
    EXPECT_EQ(f.book.Count(), 2u);
}

TEST(WeatherInfluenceBookAdd, ListedPendingWithFullWeeksRemaining)
{
    BookFixture f;
    const InfluenceResult a = f.Add(WT::MakeCircleDesc("storm", 7, 3, 0.4f, 6, InfluenceFalloff::Linear, "weather", 9), 42);
    const InfluenceInfo info = InfoOf(f.book, a.id);
    EXPECT_EQ(info.state, InfluenceState::Pending);
    EXPECT_EQ(info.weeksRemaining, 6u);
    EXPECT_EQ(info.weeksApplied, 0u);
    EXPECT_EQ(info.addedDay, 42u);
    EXPECT_EQ(info.landedDay, kNotLanded);
    EXPECT_EQ(info.desc.kind, Dia::Core::StringCRC("storm"));
    EXPECT_EQ(info.desc.source.system, Dia::Core::StringCRC("weather"));
    EXPECT_EQ(info.desc.source.entity, 9u);
    EXPECT_TRUE(info.desc.region.isCircle);
    EXPECT_EQ(info.desc.region.centre, 7u);
    EXPECT_EQ(info.desc.region.radius, 3u);
    EXPECT_FLOAT_EQ(info.desc.strength, 0.4f);
    EXPECT_EQ(info.desc.lifetimeWeeks, 6u);
    EXPECT_EQ(info.desc.falloff, InfluenceFalloff::Linear);
}

TEST(WeatherInfluenceBookReject, NotReady)
{
    BookFixture f;
    f.ready = false;
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2), InfluenceRejectReason::NotReady);
}

TEST(WeatherInfluenceBookReject, NotReadyBeatsEveryOtherFault)
{
    BookFixture f;
    f.ready = false;
    InfluenceDesc d = WT::MakeCircleDesc("nonesuch", 99999, 999, -1.0f, 0);
    ExpectReject(f, d, InfluenceRejectReason::NotReady);
}

TEST(WeatherInfluenceBookReject, BadKindIdNotInCatalogue)
{
    BookFixture f;
    ExpectReject(f, WT::MakeCircleDesc("nonesuch", 5, 2), InfluenceRejectReason::BadKind);
}

TEST(WeatherInfluenceBookReject, BadStrength)
{
    BookFixture f;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const float bad[] = { 0.0f, -0.5f, nan, inf, -inf, 1.0001f };
    for (float s : bad)
    {
        ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2, s), InfluenceRejectReason::BadStrength);
    }
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("storm", 5, 2, 1.0f)).Ok());   // exactly the max is legal
}

TEST(WeatherInfluenceBookReject, BadLifetime)
{
    BookFixture f;
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2, 0.5f, 0), InfluenceRejectReason::BadLifetime);
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2, 0.5f, 14), InfluenceRejectReason::BadLifetime);
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("storm", 5, 2, 0.5f, 13)).Ok());
}

TEST(WeatherInfluenceBookReject, EmptyRegion)
{
    BookFixture f;
    ExpectReject(f, WT::MakeSetDesc("storm", {}), InfluenceRejectReason::EmptyRegion);
}

TEST(WeatherInfluenceBookReject, CellOutOfRange)
{
    BookFixture f;
    ExpectReject(f, WT::MakeSetDesc("storm", { 1, 2, kCells }), InfluenceRejectReason::CellOutOfRange);
    ExpectReject(f, WT::MakeCircleDesc("storm", kCells, 2), InfluenceRejectReason::CellOutOfRange);
    EXPECT_TRUE(f.Add(WT::MakeSetDesc("storm", { 1, kCells - 1 })).Ok());
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("storm", kCells - 1, 2)).Ok());
}

TEST(WeatherInfluenceBookReject, RadiusTooLarge)
{
    BookFixture f;
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 33), InfluenceRejectReason::RadiusTooLarge);
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("storm", 5, 32)).Ok());
}

TEST(WeatherInfluenceBookReject, FalloffOnCellSet)
{
    BookFixture f;
    InfluenceDesc d = WT::MakeSetDesc("storm", { 1, 2 });
    d.falloff = InfluenceFalloff::Linear;
    ExpectReject(f, d, InfluenceRejectReason::FalloffOnCellSet);
    d.falloff = InfluenceFalloff::Smooth;
    ExpectReject(f, d, InfluenceRejectReason::FalloffOnCellSet);
    d.falloff = InfluenceFalloff::None;
    EXPECT_TRUE(f.Add(d).Ok());
}

TEST(WeatherInfluenceBookReject, RegionStorageFullUsesDeduplicatedTotal)
{
    BookFixture f;
    f.rules.maxSetCells = 6;
    ASSERT_TRUE(f.Add(WT::MakeSetDesc("storm", { 1, 2, 3, 4 })).Ok());
    // 4 stored; the new set has 3 distinct cells (4,5,6): the book stores per entry, so 4 + 3 = 7 > 6
    ExpectReject(f, WT::MakeSetDesc("storm", { 4, 4, 4, 5, 5, 6 }), InfluenceRejectReason::RegionStorageFull);
    // Duplicates inside the new set collapse: {7,7,7,7,8} adds 2 -> 6 total, legal
    EXPECT_TRUE(f.Add(WT::MakeSetDesc("storm", { 7, 7, 7, 7, 8 })).Ok());
    // Book is now at exactly maxSetCells; one more cell is too many
    ExpectReject(f, WT::MakeSetDesc("storm", { 9 }), InfluenceRejectReason::RegionStorageFull);
}

TEST(WeatherInfluenceBookReject, ValidationOrderFirstFailureWins)
{
    BookFixture f;
    // BadKind before BadStrength
    ExpectReject(f, WT::MakeCircleDesc("nonesuch", 5, 2, -1.0f), InfluenceRejectReason::BadKind);
    // BadStrength before BadLifetime
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2, 0.0f, 0), InfluenceRejectReason::BadStrength);
    // BadLifetime before region faults
    ExpectReject(f, WT::MakeCircleDesc("storm", kCells + 5, 99, 0.5f, 0), InfluenceRejectReason::BadLifetime);
    // CellOutOfRange before RadiusTooLarge
    ExpectReject(f, WT::MakeCircleDesc("storm", kCells + 5, 99), InfluenceRejectReason::CellOutOfRange);
    // FalloffOnCellSet before RegionStorageFull
    f.rules.maxSetCells = 1;
    InfluenceDesc d = WT::MakeSetDesc("storm", { 1, 2, 3 });
    d.falloff = InfluenceFalloff::Linear;
    ExpectReject(f, d, InfluenceRejectReason::FalloffOnCellSet);
    // Region faults before ActiveCapReached
    f.rules.maxSetCells = 8192;
    f.rules.maxActive = 1;
    ASSERT_TRUE(f.AddCircle().Ok());
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 99), InfluenceRejectReason::RadiusTooLarge);
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2), InfluenceRejectReason::ActiveCapReached);
}

TEST(WeatherInfluenceBookReject, RejectedAddDoesNotConsumeAnId)
{
    BookFixture f;
    EXPECT_EQ(f.AddCircle().id, 1u);
    ExpectReject(f, WT::MakeCircleDesc("nonesuch", 5, 2), InfluenceRejectReason::BadKind);
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2, 0.0f), InfluenceRejectReason::BadStrength);
    EXPECT_EQ(f.AddCircle().id, 2u);
}

TEST(WeatherInfluenceBookReject, RejectedAddLeavesListUnchanged)
{
    BookFixture f;
    f.AddCircle();
    f.Add(WT::MakeSetDesc("storm", { 4, 2 }));
    ExpectReject(f, WT::MakeSetDesc("storm", { 1, 2, kCells + 1 }), InfluenceRejectReason::CellOutOfRange);
    EXPECT_EQ(f.ListCount(), 2u);
    const InfluenceInfo a2 = InfoOf(f.book, 2);
    ASSERT_EQ(a2.desc.region.cells.Size(), 2u);
    EXPECT_EQ(a2.desc.region.cells[0], 2u);
    const InfluenceSnapshot snap = f.book.Latch();
    EXPECT_EQ(snap.CellCount(), 2u);   // nothing leaked into the pool
}

TEST(WeatherInfluenceBookAdd, CellSetStoredSortedAndDeduplicated)
{
    BookFixture f;
    const InfluenceResult r = f.Add(WT::MakeSetDesc("storm", { 9, 3, 3, 5 }));
    ASSERT_TRUE(r.Ok());
    const InfluenceInfo info = InfoOf(f.book, r.id);
    ASSERT_EQ(info.desc.region.cells.Size(), 3u);
    EXPECT_EQ(info.desc.region.cells[0], 3u);
    EXPECT_EQ(info.desc.region.cells[1], 5u);
    EXPECT_EQ(info.desc.region.cells[2], 9u);
    EXPECT_FALSE(info.desc.region.isCircle);
}

TEST(WeatherInfluenceBookAdd, SetsStayIndependentAcrossEntries)
{
    BookFixture f;
    const InfluenceResult a = f.Add(WT::MakeSetDesc("storm", { 5, 1 }));
    const InfluenceResult b = f.Add(WT::MakeSetDesc("warmer", { 8, 7, 6 }));
    f.book.Remove(a.id);
    const InfluenceInfo info = InfoOf(f.book, b.id);
    ASSERT_EQ(info.desc.region.cells.Size(), 3u);
    EXPECT_EQ(info.desc.region.cells[0], 6u);
    EXPECT_EQ(info.desc.region.cells[2], 8u);
}

TEST(WeatherInfluenceBookActive, SixtyFifthAddIsCapReachedAndNothingDropped)
{
    BookFixture f;
    for (uint32_t i = 0; i < 64; ++i) { ASSERT_TRUE(f.AddCircle().Ok()) << i; }
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2), InfluenceRejectReason::ActiveCapReached);
    EXPECT_EQ(f.ListCount(), 64u);
    EXPECT_TRUE(IsListed(f.book, 1));
    EXPECT_TRUE(IsListed(f.book, 64));
}

TEST(WeatherInfluenceBookActive, RemoveFreesASlotAtOnce)
{
    BookFixture f;
    for (uint32_t i = 0; i < 64; ++i) { f.AddCircle(); }
    EXPECT_TRUE(f.book.Remove(10));
    const InfluenceResult r = f.AddCircle();
    EXPECT_TRUE(r.Ok());
    EXPECT_EQ(r.id, 65u);   // ids are never reused
}

TEST(WeatherInfluenceBookActive, LoweringMaxActiveKeepsEntriesAndRejectsUntilBelow)
{
    BookFixture f;
    for (uint32_t i = 0; i < 5; ++i) { f.AddCircle(); }
    f.rules.maxActive = 3;
    EXPECT_EQ(f.ListCount(), 5u);
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2), InfluenceRejectReason::ActiveCapReached);
    f.book.Remove(1);
    f.book.Remove(2);   // 3 left, still not below the cap
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2), InfluenceRejectReason::ActiveCapReached);
    f.book.Remove(3);   // 2 left
    EXPECT_TRUE(f.AddCircle().Ok());
}

TEST(WeatherInfluenceBookActive, ImpulseKindCountsTowardCapForWholeLifetime)
{
    BookFixture f;
    f.rules.maxActive = 1;
    ASSERT_TRUE(f.AddCircle("storm", 3).Ok());
    for (int week = 0; week < 3; ++week)
    {
        ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2), InfluenceRejectReason::ActiveCapReached);
        f.book.Latch();
        f.book.Age(100 + week);
    }
    EXPECT_TRUE(f.AddCircle().Ok());   // expired after its 3rd cycle
}

TEST(WeatherInfluenceBookRemove, UnknownOrRemovedIdReturnsFalseAndChangesNothing)
{
    BookFixture f;
    f.AddCircle();
    const uint32_t rev = f.book.Revision();
    EXPECT_FALSE(f.book.Remove(99));
    EXPECT_FALSE(f.book.Remove(0));
    EXPECT_EQ(f.book.Revision(), rev);
    EXPECT_TRUE(f.book.Remove(1));
    const uint32_t rev2 = f.book.Revision();
    EXPECT_FALSE(f.book.Remove(1));
    EXPECT_EQ(f.book.Revision(), rev2);
    EXPECT_EQ(f.ListCount(), 0u);
}

TEST(WeatherInfluenceBookRemove, RemoveBySourceRemovesAllMatchingAndCounts)
{
    BookFixture f;
    f.Add(WT::MakeCircleDesc("storm", 5, 2, 0.5f, 4, InfluenceFalloff::Smooth, "alpha"));
    f.Add(WT::MakeCircleDesc("storm", 5, 2, 0.5f, 4, InfluenceFalloff::Smooth, "beta"));
    f.Add(WT::MakeSetDesc("storm", { 1, 2 }, 0.5f, 4, "alpha"));
    const uint32_t rev = f.book.Revision();
    EXPECT_EQ(f.book.RemoveBySource(Dia::Core::StringCRC("nobody")), 0u);
    EXPECT_EQ(f.book.Revision(), rev);
    EXPECT_EQ(f.book.RemoveBySource(Dia::Core::StringCRC("alpha")), 2u);
    EXPECT_NE(f.book.Revision(), rev);
    ASSERT_EQ(f.ListCount(), 1u);
    EXPECT_TRUE(IsListed(f.book, 2));
}

TEST(WeatherInfluenceBookRemove, PoolStaysConsistentAfterRemovingMiddleSet)
{
    BookFixture f;
    f.Add(WT::MakeSetDesc("storm", { 1, 2 }));
    const InfluenceResult mid = f.Add(WT::MakeSetDesc("storm", { 10, 11, 12 }));
    const InfluenceResult last = f.Add(WT::MakeSetDesc("storm", { 20, 21 }));
    f.book.Remove(mid.id);
    const InfluenceSnapshot snap = f.book.Latch();
    ASSERT_EQ(snap.Count(), 2u);
    EXPECT_EQ(snap.Entry(1).id, last.id);
    ASSERT_EQ(snap.Entry(1).cellsCount, 2u);
    EXPECT_EQ(snap.Cells(snap.Entry(1))[0], 20u);
    EXPECT_EQ(snap.Cells(snap.Entry(1))[1], 21u);
    EXPECT_EQ(snap.Cells(snap.Entry(0))[1], 2u);
}

TEST(WeatherInfluenceBookClear, ClearEmptiesAndResetsIdCounter)
{
    BookFixture f;
    f.AddCircle();
    f.AddCircle();
    const uint32_t rev = f.book.Revision();
    f.book.Clear();
    EXPECT_NE(f.book.Revision(), rev);
    EXPECT_EQ(f.ListCount(), 0u);
    EXPECT_EQ(f.AddCircle().id, 1u);
}

TEST(WeatherInfluenceBookRevision, ChangesOnAddRemoveLatchAgeClearOnly)
{
    BookFixture f;
    uint32_t rev = f.book.Revision();
    f.AddCircle();
    EXPECT_NE(f.book.Revision(), rev); rev = f.book.Revision();
    f.book.Latch();
    EXPECT_NE(f.book.Revision(), rev); rev = f.book.Revision();
    f.book.Age(5);
    EXPECT_NE(f.book.Revision(), rev); rev = f.book.Revision();
    f.book.Remove(1);
    EXPECT_NE(f.book.Revision(), rev); rev = f.book.Revision();
    f.book.Clear();
    EXPECT_NE(f.book.Revision(), rev); rev = f.book.Revision();

    // Reads and rejected calls do not move it
    f.ListCount();
    f.book.Count();
    f.book.Remove(77);
    f.Add(WT::MakeCircleDesc("nonesuch", 1, 1));
    EXPECT_EQ(f.book.Revision(), rev);
}

TEST(WeatherInfluenceBookLifecycle, PendingThenInFlightThenActive)
{
    BookFixture f;
    const InfluenceResult r = f.AddCircle("storm", 5);
    EXPECT_EQ(InfoOf(f.book, r.id).state, InfluenceState::Pending);
    f.book.Latch();
    EXPECT_EQ(InfoOf(f.book, r.id).state, InfluenceState::InFlight);
    f.book.Age(70);
    const InfluenceInfo info = InfoOf(f.book, r.id);
    EXPECT_EQ(info.state, InfluenceState::Active);
    EXPECT_EQ(info.weeksApplied, 1u);
    EXPECT_EQ(info.weeksRemaining, 4u);
}

TEST(WeatherInfluenceBookLifecycle, LandedDayIsNotLandedUntilFirstAgeThenCommitDay)
{
    BookFixture f;
    const InfluenceResult r = f.AddCircle("storm", 5);
    EXPECT_EQ(InfoOf(f.book, r.id).landedDay, kNotLanded);
    f.book.Latch();
    EXPECT_EQ(InfoOf(f.book, r.id).landedDay, kNotLanded);
    f.book.Age(77);
    EXPECT_EQ(InfoOf(f.book, r.id).landedDay, 77u);
    f.book.Latch();
    f.book.Age(84);
    EXPECT_EQ(InfoOf(f.book, r.id).landedDay, 77u);   // stamped once
}

TEST(WeatherInfluenceBookLifecycle, LatchWithoutAgeLeavesWeeksAppliedAtZero)
{
    BookFixture f;
    const InfluenceResult r = f.AddCircle("storm", 5);
    f.book.Latch();
    f.book.Latch();
    const InfluenceInfo info = InfoOf(f.book, r.id);
    EXPECT_EQ(info.weeksApplied, 0u);
    EXPECT_EQ(info.weeksRemaining, 5u);
    EXPECT_EQ(info.state, InfluenceState::InFlight);
}

TEST(WeatherInfluenceBookLifecycle, AgeWithoutLatchChangesNothingOnEntries)
{
    BookFixture f;
    const InfluenceResult r = f.AddCircle("storm", 5);
    f.book.Age(10);
    const InfluenceInfo info = InfoOf(f.book, r.id);
    EXPECT_EQ(info.weeksApplied, 0u);
    EXPECT_EQ(info.state, InfluenceState::Pending);
}

TEST(WeatherInfluenceBookLifecycle, AddedAfterLatchIsNotAgedByThatCycle)
{
    BookFixture f;
    const InfluenceResult early = f.AddCircle("storm", 5);
    f.book.Latch();
    const InfluenceResult late = f.AddCircle("storm", 5);
    f.book.Age(10);
    EXPECT_EQ(InfoOf(f.book, early.id).weeksApplied, 1u);
    EXPECT_EQ(InfoOf(f.book, late.id).weeksApplied, 0u);
    EXPECT_EQ(InfoOf(f.book, late.id).state, InfluenceState::Pending);
}

TEST(WeatherInfluenceBookLifecycle, LivesExactlyLifetimeWeeksCycles)
{
    BookFixture f;
    const InfluenceResult r = f.AddCircle("storm", 3);
    for (uint32_t week = 1; week <= 3; ++week)
    {
        EXPECT_TRUE(IsListed(f.book, r.id)) << "before cycle " << week;
        f.book.Latch();
        f.book.Age(week * 7);
    }
    EXPECT_FALSE(IsListed(f.book, r.id));
    EXPECT_EQ(f.book.Count(), 0u);
}

TEST(WeatherInfluenceBookLifecycle, LifetimeOneExpiresAfterFirstCycle)
{
    BookFixture f;
    const InfluenceResult r = f.AddCircle("storm", 1);
    const InfluenceSnapshot snap = f.book.Latch();
    ASSERT_EQ(snap.Count(), 1u);
    f.book.Age(7);
    EXPECT_FALSE(IsListed(f.book, r.id));
}

TEST(WeatherInfluenceBookLifecycle, ExpiryFreesASlotAndCompactsPool)
{
    BookFixture f;
    f.rules.maxActive = 2;
    f.Add(WT::MakeSetDesc("storm", { 1, 2, 3 }, 0.5f, 1));
    const InfluenceResult keep = f.Add(WT::MakeSetDesc("storm", { 40, 41 }, 0.5f, 5));
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2), InfluenceRejectReason::ActiveCapReached);
    f.book.Latch();
    f.book.Age(7);
    EXPECT_EQ(f.book.Count(), 1u);
    EXPECT_TRUE(f.AddCircle().Ok());
    const InfluenceSnapshot snap = f.book.Latch();
    ASSERT_EQ(snap.Count(), 2u);
    EXPECT_EQ(snap.Entry(0).id, keep.id);
    EXPECT_EQ(snap.Cells(snap.Entry(0))[0], 40u);
    EXPECT_EQ(snap.Cells(snap.Entry(0))[1], 41u);
}

TEST(WeatherInfluenceSnapshot, EmptyBookGivesEmptySnapshot)
{
    BookFixture f;
    const InfluenceSnapshot snap = f.book.Latch();
    EXPECT_TRUE(snap.IsEmpty());
    EXPECT_EQ(snap.Count(), 0u);
    EXPECT_TRUE(InfluenceSnapshot().IsEmpty());
}

TEST(WeatherInfluenceSnapshot, EntryCopiesKindRowRegionAndStrength)
{
    BookFixture f;
    f.Add(WT::MakeCircleDesc("storm", 12, 4, 0.7f, 6, InfluenceFalloff::Linear));
    f.Add(WT::MakeCircleDesc("wetter", 3, 1, 0.2f, 2, InfluenceFalloff::None));
    const InfluenceSnapshot snap = f.book.Latch();
    ASSERT_EQ(snap.Count(), 2u);
    const InfluenceSnapshotEntry& a = snap.Entry(0);
    EXPECT_EQ(a.id, 1u);
    EXPECT_EQ(a.kind, Dia::Core::StringCRC("storm"));
    EXPECT_EQ(a.mode, InfluenceMode::Impulse);
    EXPECT_FLOAT_EQ(a.pressure, -0.3f);
    EXPECT_FLOAT_EQ(a.moisture, 0.2f);
    EXPECT_FLOAT_EQ(a.temperature, 0.0f);
    EXPECT_FLOAT_EQ(a.water, 0.0f);
    EXPECT_TRUE(a.isCircle);
    EXPECT_EQ(a.centre, 12u);
    EXPECT_EQ(a.radius, 4u);
    EXPECT_EQ(a.cellsCount, 0u);
    EXPECT_FLOAT_EQ(a.strength, 0.7f);
    EXPECT_EQ(a.falloff, InfluenceFalloff::Linear);
    const InfluenceSnapshotEntry& b = snap.Entry(1);
    EXPECT_EQ(b.id, 2u);
    EXPECT_FLOAT_EQ(b.water, 1.0f);
    EXPECT_FLOAT_EQ(b.moisture, 0.15f);
    EXPECT_EQ(b.falloff, InfluenceFalloff::None);
}

TEST(WeatherInfluenceSnapshot, EntriesInAscendingIdOrder)
{
    BookFixture f;
    for (int i = 0; i < 6; ++i) { f.AddCircle(); }
    f.book.Remove(3);
    f.AddCircle();
    const InfluenceSnapshot snap = f.book.Latch();
    ASSERT_EQ(snap.Count(), 6u);
    for (uint32_t i = 1; i < snap.Count(); ++i) { EXPECT_LT(snap.Entry(i - 1).id, snap.Entry(i).id); }
}

TEST(WeatherInfluenceSnapshot, IsACopyUnaffectedByLaterAddAndRemove)
{
    BookFixture f;
    const InfluenceResult a = f.Add(WT::MakeSetDesc("storm", { 5, 6, 7 }));
    const InfluenceSnapshot snap = f.book.Latch();
    f.book.Remove(a.id);
    f.AddCircle("wetter");
    f.AddCircle("wetter");
    ASSERT_EQ(snap.Count(), 1u);
    EXPECT_EQ(snap.Entry(0).id, a.id);
    EXPECT_FLOAT_EQ(snap.Entry(0).pressure, -0.3f);
    ASSERT_EQ(snap.Entry(0).cellsCount, 3u);
    EXPECT_EQ(snap.Cells(snap.Entry(0))[0], 5u);
    EXPECT_EQ(snap.Cells(snap.Entry(0))[2], 7u);
}

TEST(WeatherInfluenceSnapshot, CopiedSnapshotKeepsEntriesAndCells)
{
    BookFixture f;
    f.Add(WT::MakeSetDesc("storm", { 5, 6, 7 }));
    f.AddCircle();
    const InfluenceSnapshot original = f.book.Latch();
    InfluenceSnapshot copy(original);
    InfluenceSnapshot assigned;
    assigned = original;
    for (const InfluenceSnapshot* s : { &copy, &assigned })
    {
        ASSERT_EQ(s->Count(), 2u);
        ASSERT_EQ(s->Entry(0).cellsCount, 3u);
        EXPECT_EQ(s->Cells(s->Entry(0))[1], 6u);
        EXPECT_EQ(s->Entry(1).id, 2u);
    }
    assigned = InfluenceSnapshot();
    EXPECT_TRUE(assigned.IsEmpty());
    EXPECT_FALSE(original.IsEmpty());
}

TEST(WeatherInfluenceSnapshot, FiresImpulseOnlyForImpulseKindAtWeeksAppliedZero)
{
    BookFixture f;
    f.AddCircle("storm", 5);
    f.AddCircle("steady", 5);   // sustained fixture kind
    InfluenceSnapshot s1 = f.book.Latch();
    ASSERT_EQ(s1.Count(), 2u);
    EXPECT_TRUE(s1.Entry(0).firesImpulse);
    EXPECT_FALSE(s1.Entry(1).firesImpulse);
    EXPECT_EQ(s1.Entry(1).mode, InfluenceMode::Sustained);
    EXPECT_FLOAT_EQ(s1.Entry(1).temperature, 0.05f);

    // A discarded step: latch again with no Age; the impulse still fires (weeksApplied is 0)
    InfluenceSnapshot s2 = f.book.Latch();
    EXPECT_TRUE(s2.Entry(0).firesImpulse);

    f.book.Age(7);
    InfluenceSnapshot s3 = f.book.Latch();
    EXPECT_FALSE(s3.Entry(0).firesImpulse);
    EXPECT_FALSE(s3.Entry(1).firesImpulse);
}

TEST(WeatherInfluenceBookLatch, LatchIntoReusesStorageAndReplacesContents)
{
    BookFixture f;
    f.Add(WT::MakeSetDesc("storm", { 5, 6, 7 }));
    f.AddCircle();
    InfluenceSnapshot out;
    f.book.LatchInto(out);
    ASSERT_EQ(out.Count(), 2u);
    f.book.Remove(1);
    f.book.LatchInto(out);
    ASSERT_EQ(out.Count(), 1u);
    EXPECT_EQ(out.Entry(0).id, 2u);
    EXPECT_EQ(out.CellCount(), 0u);
}

TEST(WeatherInfluenceBookList, ReplacesPreviousContentsOfOutput)
{
    BookFixture f;
    f.Add(WT::MakeSetDesc("storm", { 5, 6, 7 }));
    f.AddCircle();
    DynamicArray<InfluenceInfo> out(10);
    f.book.List(out);
    EXPECT_EQ(out.Size(), 2u);
    f.book.Remove(1);
    f.book.List(out);
    ASSERT_EQ(out.Size(), 1u);
    EXPECT_EQ(out[0].id, 2u);
}

TEST(WeatherInfluenceBookList, GrowsUndersizedOutput)
{
    BookFixture f;
    f.AddCircle();
    f.AddCircle();
    f.AddCircle();
    DynamicArray<InfluenceInfo> out;
    f.book.List(out);
    EXPECT_EQ(out.Size(), 3u);
}

TEST(WeatherInfluenceRegion, CopyIsDeep)
{
    InfluenceDesc a = WT::MakeSetDesc("storm", { 1, 2, 3 });
    InfluenceDesc b;
    b = a;
    a.region.cells[0] = 99;
    ASSERT_EQ(b.region.cells.Size(), 3u);
    EXPECT_EQ(b.region.cells[0], 1u);
    const InfluenceDesc c(a);
    EXPECT_EQ(c.region.cells[0], 99u);
}

TEST(WeatherInfluenceBookAdd, EntryCapacityIsTheHardCeiling)
{
    BookFixture f;
    f.rules.maxActive = 1000;   // above the fixed capacity of the book
    for (uint32_t i = 0; i < InfluenceBook::kMaxEntries; ++i) { ASSERT_TRUE(f.AddCircle().Ok()) << i; }
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2), InfluenceRejectReason::ActiveCapReached);
}

// ---------------------------------------------------------------------------------------------------------------
// Task 21: edge cases (AC 3, 6, 25, 26, 30)
// ---------------------------------------------------------------------------------------------------------------

// AC 3: the strength cap is inclusive, and the next representable float above it is rejected.
TEST(WeatherInfluenceBookEdge, StrengthExactlyMaxIsLegalAndTheNextFloatUpIsBadStrength)
{
    BookFixture f;
    const float max = f.rules.maxStrength;
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("storm", 5, 2, max)).Ok());
    const float above = std::nextafter(max, std::numeric_limits<float>::infinity());
    ASSERT_GT(above, max);
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 2, above), InfluenceRejectReason::BadStrength);
    const float tiny = std::numeric_limits<float>::denorm_min();
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("storm", 5, 2, tiny)).Ok()) << "any positive finite strength up to the max is legal";
}

// AC 3: lifetime 1 and max_lifetime_weeks are legal, one past is not.
TEST(WeatherInfluenceBookEdge, LifetimeOneAndMaxAreLegalAndOnePastMaxIsBadLifetime)
{
    BookFixture f;
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("warmer", 5, 2, 0.5f, 1)).Ok());
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("warmer", 5, 2, 0.5f, static_cast<uint16_t>(f.rules.maxLifetimeWeeks))).Ok());
    ExpectReject(f, WT::MakeCircleDesc("warmer", 5, 2, 0.5f, static_cast<uint16_t>(f.rules.maxLifetimeWeeks + 1)),
                 InfluenceRejectReason::BadLifetime);
    f.rules.maxLifetimeWeeks = 52;
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("warmer", 5, 2, 0.5f, 52)).Ok());
    ExpectReject(f, WT::MakeCircleDesc("warmer", 5, 2, 0.5f, 53), InfluenceRejectReason::BadLifetime);
}

// AC 3: radius 64 is legal at max_radius 64 (the sidecar maximum), 65 is RadiusTooLarge, and max_radius 0 allows radius 0 only.
TEST(WeatherInfluenceBookEdge, RadiusSixtyFourIsLegalAtMaxRadiusSixtyFourAndSixtyFiveIsRadiusTooLarge)
{
    BookFixture f;
    f.rules.maxRadius = 64;
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("storm", 5, 64)).Ok());
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 65), InfluenceRejectReason::RadiusTooLarge);
    f.rules.maxRadius = 0;
    EXPECT_TRUE(f.Add(WT::MakeCircleDesc("storm", 5, 0)).Ok());
    ExpectReject(f, WT::MakeCircleDesc("storm", 5, 1), InfluenceRejectReason::RadiusTooLarge);
}

// A cell set holding every cell of the world is legal and latches every cell.
TEST(WeatherInfluenceBookEdge, CellSetOfEveryCellIsAcceptedAndLatchedWhole)
{
    BookFixture f;
    InfluenceDesc d;
    d.kind = WT::KindId("wetter");
    d.source.system = Dia::Core::StringCRC("test");
    d.region.isCircle = false;
    d.region.cells.Reserve(kCells);
    for (uint32_t c = 0; c < kCells; ++c) { d.region.cells.Add(c); }
    d.strength = 0.5f;
    d.lifetimeWeeks = 2;
    d.falloff = InfluenceFalloff::None;
    ASSERT_TRUE(f.Add(d).Ok());
    const InfluenceSnapshot snap = f.book.Latch();
    ASSERT_EQ(snap.Count(), 1u);
    ASSERT_EQ(snap.Entry(0).cellsCount, kCells);
    EXPECT_EQ(snap.Cells(snap.Entry(0))[0], 0u);
    EXPECT_EQ(snap.Cells(snap.Entry(0))[kCells - 1], kCells - 1);
}

// AC 6, 26: add then remove before any Latch leaves nothing to latch, frees the slot, and the id is not reused.
TEST(WeatherInfluenceBookEdge, AddThenRemoveBeforeAnyLatchLeavesAnEmptySnapshotAndNoReuseOfTheId)
{
    BookFixture f;
    const InfluenceResult a = f.AddCircle("storm", 4);
    ASSERT_TRUE(a.Ok());
    EXPECT_TRUE(f.book.Remove(a.id));
    EXPECT_EQ(f.book.Count(), 0u);
    const InfluenceSnapshot snap = f.book.Latch();
    EXPECT_TRUE(snap.IsEmpty());
    f.book.Age(7);
    EXPECT_EQ(f.book.Count(), 0u);
    const InfluenceResult b = f.AddCircle("storm", 4);
    EXPECT_GT(b.id, a.id);
}

// AC 30: removing an in-flight entry between Latch and Age (the apply step) drops it, ages the rest, and the latched copy
// is unaffected.
TEST(WeatherInfluenceBookEdge, RemoveBetweenLatchAndAgeDropsOnlyThatEntryAndAgesTheOthers)
{
    BookFixture f;
    const InfluenceResult a = f.AddCircle("storm", 3);
    const InfluenceResult b = f.AddCircle("warmer", 3);
    const InfluenceResult c = f.AddCircle("wetter", 1);
    const InfluenceSnapshot snap = f.book.Latch();
    ASSERT_EQ(snap.Count(), 3u);
    EXPECT_TRUE(f.book.Remove(b.id));
    DynamicArray<InfluenceInfo> expired(8);
    f.book.Age(7, &expired);
    EXPECT_FALSE(IsListed(f.book, b.id));
    EXPECT_TRUE(IsListed(f.book, a.id));
    EXPECT_FALSE(IsListed(f.book, c.id)) << "lifetime 1 expires in this Age";
    EXPECT_EQ(InfoOf(f.book, a.id).weeksApplied, 1u);
    EXPECT_EQ(expired.Size(), 1u) << "only the expiring entry is reported, not the removed one";
    EXPECT_EQ(snap.Count(), 3u);
}

// A second Age without a Latch in between does not age again.
TEST(WeatherInfluenceBookEdge, AgeTwiceAfterOneLatchAgesOnce)
{
    BookFixture f;
    const InfluenceResult a = f.AddCircle("storm", 5);
    f.book.Latch();
    f.book.Age(7);
    f.book.Age(14);
    EXPECT_EQ(InfoOf(f.book, a.id).weeksApplied, 1u);
    EXPECT_EQ(InfoOf(f.book, a.id).state, InfluenceState::Active);
}

// AC 3: a one-cell world accepts cell 0 only.
TEST(WeatherInfluenceBookEdge, OneCellWorldAcceptsOnlyCellZero)
{
    BookFixture f;
    EXPECT_EQ(f.book.Add(WT::MakeCircleDesc("storm", 0, 3), 1, f.rules, f.cat, 1, true).reason, InfluenceRejectReason::None);
    EXPECT_EQ(f.book.Add(WT::MakeCircleDesc("storm", 1, 3), 1, f.rules, f.cat, 1, true).reason, InfluenceRejectReason::CellOutOfRange);
    EXPECT_EQ(f.book.Add(WT::MakeSetDesc("storm", { 0, 1 }), 1, f.rules, f.cat, 1, true).reason, InfluenceRejectReason::CellOutOfRange);
    EXPECT_EQ(f.book.Add(WT::MakeSetDesc("storm", { 0 }), 1, f.rules, f.cat, 1, true).reason, InfluenceRejectReason::None);
}
