// A4 Weather Influence Task 14: save codec (Encode/Decode/Validate) and InfluenceBook::Restore.
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherInfluenceCodec.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <string>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    using namespace Draoi::HexWorld::Weather::Testing;
    using Dia::Core::Containers::DynamicArray;

    constexpr uint32_t kCells = 1000;

    struct Fx
    {
        InfluenceKindCatalogue catalogue;
        InfluenceRules         rules = DefaultTestRules();
        InfluenceBook          book;

        Fx() { EXPECT_TRUE(BuildFixtureCatalogue(catalogue)); }

        InfluenceId Add(const InfluenceDesc& d, uint32_t day = 10)
        {
            const InfluenceResult r = book.Add(d, day, rules, catalogue, kCells, true);
            EXPECT_TRUE(r.Ok());
            return r.id;
        }
    };

    // Real JSON text and back.
    Json::Value ThroughText(const Json::Value& v)
    {
        Json::StreamWriterBuilder b;
        b["indentation"] = "";
        const std::string text = Json::writeString(b, v);
        return ParseJsonText(text);
    }

    void ExpectSameList(const InfluenceBook& a, const InfluenceBook& b, bool expectLandedReset)
    {
        DynamicArray<InfluenceInfo> la, lb;
        a.List(la);
        b.List(lb);
        ASSERT_EQ(la.Size(), lb.Size());
        for (uint32_t i = 0; i < la.Size(); ++i)
        {
            const InfluenceInfo& x = la[i];
            const InfluenceInfo& y = lb[i];
            EXPECT_EQ(x.id, y.id);
            EXPECT_EQ(x.desc.kind, y.desc.kind);
            EXPECT_EQ(x.desc.source.system, y.desc.source.system);
            EXPECT_EQ(x.desc.source.entity, y.desc.source.entity);
            EXPECT_EQ(x.desc.region.isCircle, y.desc.region.isCircle);
            EXPECT_EQ(x.desc.region.centre, y.desc.region.centre);
            EXPECT_EQ(x.desc.region.radius, y.desc.region.radius);
            ASSERT_EQ(x.desc.region.cells.Size(), y.desc.region.cells.Size());
            for (uint32_t c = 0; c < x.desc.region.cells.Size(); ++c) { EXPECT_EQ(x.desc.region.cells[c], y.desc.region.cells[c]); }
            EXPECT_EQ(x.desc.strength, y.desc.strength);   // bit-identical float through text
            EXPECT_EQ(x.desc.lifetimeWeeks, y.desc.lifetimeWeeks);
            EXPECT_EQ(x.desc.falloff, y.desc.falloff);
            EXPECT_EQ(x.addedDay, y.addedDay);
            EXPECT_EQ(x.weeksApplied, y.weeksApplied);
            EXPECT_EQ(x.weeksRemaining, y.weeksRemaining);
            EXPECT_EQ(x.state, y.state);
            if (expectLandedReset) { EXPECT_EQ(y.landedDay, kNotLanded); } else { EXPECT_EQ(x.landedDay, y.landedDay); }
        }
    }

    void ExpectSameSnapshot(const InfluenceSnapshot& a, const InfluenceSnapshot& b)
    {
        ASSERT_EQ(a.Count(), b.Count());
        ASSERT_EQ(a.CellCount(), b.CellCount());
        for (uint32_t i = 0; i < a.Count(); ++i)
        {
            const InfluenceSnapshotEntry& x = a.Entry(i);
            const InfluenceSnapshotEntry& y = b.Entry(i);
            EXPECT_EQ(x.id, y.id);
            EXPECT_EQ(x.kind, y.kind);
            EXPECT_EQ(x.mode, y.mode);
            EXPECT_EQ(x.pressure, y.pressure);
            EXPECT_EQ(x.temperature, y.temperature);
            EXPECT_EQ(x.moisture, y.moisture);
            EXPECT_EQ(x.water, y.water);
            EXPECT_EQ(x.isCircle, y.isCircle);
            EXPECT_EQ(x.centre, y.centre);
            EXPECT_EQ(x.radius, y.radius);
            EXPECT_EQ(x.cellsCount, y.cellsCount);
            EXPECT_EQ(x.strength, y.strength);
            EXPECT_EQ(x.falloff, y.falloff);
            EXPECT_EQ(x.firesImpulse, y.firesImpulse);
            for (uint32_t c = 0; c < x.cellsCount; ++c) { EXPECT_EQ(a.Cells(x)[c], b.Cells(y)[c]); }
        }
    }

    // Encode -> real text -> parse -> decode -> restore into a pre-populated book.
    void RoundTrip(Fx& f, InfluenceBook& target)
    {
        target.Add(MakeCircleDesc("storm", 1, 1), 1, f.rules, f.catalogue, kCells, true);   // junk to be replaced
        Json::Value encoded;
        ASSERT_TRUE(EncodeInfluences(f.book, encoded));
        const Json::Value parsed = ThroughText(encoded);
        InfluenceBookState state;
        InfluenceCodecError err;
        ASSERT_TRUE(DecodeInfluences(parsed, kCells, f.rules, f.catalogue, state, err)) << err.Message().AsCStr();
        ASSERT_TRUE(target.Restore(state));
    }

    // A valid two-item document used by the defect table: id 1 circle (storm), id 2 cell set (wetter, 3 cells).
    Json::Value ValidDoc(Fx& f)
    {
        f.Add(MakeCircleDesc("storm", 120, 3, 0.6f, 8, InfluenceFalloff::Smooth, "weather", 7));
        f.Add(MakeSetDesc("wetter", { 4, 9, 30 }, 0.4f, 5));
        Json::Value v;
        EXPECT_TRUE(EncodeInfluences(f.book, v));
        return ThroughText(v);
    }

    struct Defect
    {
        const char* name;
        const char* keyPart;
        std::function<void(Json::Value&)> mutate;
        std::function<void(InfluenceRules&)> rules;
    };

    InfluenceKindCatalogue CatalogueWithoutStorm()
    {
        const Json::Value sidecar = ParseJsonText(
            "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
            "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
            "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
            "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
            "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}");
        const Json::Value data = ParseJsonText(
            "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
            "{\"id\":\"wetter\",\"name\":\"Wetter\",\"mode\":\"sustained\",\"moisture\":0.15,\"water\":1.0}]}");
        InfluenceKindCatalogue c;
        InfluenceKindError err;
        EXPECT_TRUE(c.Load(data, sidecar, "fixture", err));
        return c;
    }
}

TEST(WeatherInfluenceSave, RoundTripPendingAndActiveIsIdentical)
{
    Fx f;
    f.Add(MakeCircleDesc("storm", 120, 3, 0.6f, 8, InfluenceFalloff::Smooth, "weather", 7), 5);
    f.Add(MakeSetDesc("wetter", { 4, 9, 30 }, 0.4f, 5), 6);
    f.book.Latch();
    f.book.Age(50);                                                        // both active, weeksApplied 1
    f.Add(MakeCircleDesc("warmer", 700, 2, 0.1f, 4, InfluenceFalloff::Linear), 51);   // pending

    InfluenceBook restored;
    RoundTrip(f, restored);
    ExpectSameList(f.book, restored, true);
    EXPECT_EQ(restored.Count(), 3u);

    ExpectSameSnapshot(f.book.Latch(), restored.Latch());
}

TEST(WeatherInfluenceSave, RoundTripInFlightEntriesAreIdenticalAndStayInFlight)
{
    Fx f;
    f.Add(MakeCircleDesc("storm", 120, 3, 0.6f, 8));
    f.Add(MakeSetDesc("steady", { 1, 2 }, 0.25f, 3));
    f.book.Latch();                                                        // both in flight
    f.Add(MakeCircleDesc("cooler", 50, 1, 0.3f, 2));                       // pending

    InfluenceBook restored;
    RoundTrip(f, restored);
    ExpectSameList(f.book, restored, true);

    DynamicArray<InfluenceInfo> l;
    restored.List(l);
    ASSERT_EQ(l.Size(), 3u);
    EXPECT_EQ(l[0].state, InfluenceState::InFlight);
    EXPECT_EQ(l[1].state, InfluenceState::InFlight);
    EXPECT_EQ(l[2].state, InfluenceState::Pending);
}

TEST(WeatherInfluenceSave, InFlightEntryAgesExactlyOnceAfterRestore)
{
    Fx f;
    const InfluenceId a = f.Add(MakeCircleDesc("storm", 120, 3, 0.6f, 8));
    f.book.Latch();
    const InfluenceId pending = f.Add(MakeCircleDesc("warmer", 5, 1, 0.2f, 4));

    InfluenceBook restored;
    RoundTrip(f, restored);
    restored.Age(321);

    DynamicArray<InfluenceInfo> l;
    restored.List(l);
    ASSERT_EQ(l.Size(), 2u);
    EXPECT_EQ(l[0].id, a);
    EXPECT_EQ(l[0].weeksApplied, 1u);
    EXPECT_EQ(l[0].state, InfluenceState::Active);
    EXPECT_EQ(l[0].landedDay, 321u);
    EXPECT_EQ(l[1].id, pending);
    EXPECT_EQ(l[1].weeksApplied, 0u);
    EXPECT_EQ(l[1].state, InfluenceState::Pending);

    restored.Age(400);   // nothing is in flight now: no second ageing
    restored.List(l);
    EXPECT_EQ(l[0].weeksApplied, 1u);
}

TEST(WeatherInfluenceSave, NextIdIsRestoredSoIdsContinueTheSequence)
{
    Fx f;
    f.Add(MakeCircleDesc("storm", 1, 1));                // id 1
    const InfluenceId b = f.Add(MakeCircleDesc("warmer", 2, 1));   // id 2
    const InfluenceId c = f.Add(MakeCircleDesc("cooler", 3, 1));   // id 3
    EXPECT_TRUE(f.book.Remove(c));                       // highest id gone, next id must still be 4
    ASSERT_EQ(b, 2u);

    InfluenceBook restored;
    RoundTrip(f, restored);
    const InfluenceResult r = restored.Add(MakeCircleDesc("storm", 9, 1), 20, f.rules, f.catalogue, kCells, true);
    ASSERT_TRUE(r.Ok());
    EXPECT_EQ(r.id, 4u);
}

TEST(WeatherInfluenceSave, LandedDayIsNotSaved)
{
    Fx f;
    f.Add(MakeCircleDesc("storm", 120, 3, 0.6f, 8));
    f.book.Latch();
    f.book.Age(77);
    DynamicArray<InfluenceInfo> l;
    f.book.List(l);
    ASSERT_EQ(l[0].landedDay, 77u);

    Json::Value encoded;
    ASSERT_TRUE(EncodeInfluences(f.book, encoded));
    EXPECT_FALSE(encoded["items"][0u].isMember("landed_day"));

    InfluenceBook restored;
    RoundTrip(f, restored);
    restored.List(l);
    ASSERT_EQ(l.Size(), 1u);
    EXPECT_EQ(l[0].landedDay, kNotLanded);
    EXPECT_EQ(l[0].weeksApplied, 1u);
}

TEST(WeatherInfluenceSave, EmptyBookRoundTrips)
{
    Fx f;
    Json::Value encoded;
    ASSERT_TRUE(EncodeInfluences(f.book, encoded));
    InfluenceBookState state;
    InfluenceCodecError err;
    ASSERT_TRUE(DecodeInfluences(ThroughText(encoded), kCells, f.rules, f.catalogue, state, err));
    EXPECT_EQ(state.items.Size(), 0u);
    EXPECT_EQ(state.nextId, 1u);
}

TEST(WeatherInfluenceSave, ValidDocumentValidates)
{
    Fx f;
    const Json::Value doc = ValidDoc(f);
    InfluenceCodecError err;
    EXPECT_TRUE(ValidateInfluences(doc, kCells, f.rules, f.catalogue, err)) << err.Message().AsCStr();
}

TEST(WeatherInfluenceSave, EveryListedDefectIsRejectedNamingTheKeyAndMutatingNothing)
{
    const Defect defects[] = {
        { "items over max_active",       "items",                      [](Json::Value&) {}, [](InfluenceRules& r) { r.maxActive = 1; } },
        { "id not ascending",            "items[1].id",                [](Json::Value& v) { v["items"][1u]["id"] = 1; }, nullptr },
        { "id equal to next_id",         "items[1].id",                [](Json::Value& v) { v["items"][1u]["id"] = v["next_id"]; }, nullptr },
        { "unknown kind",                "items[0].kind",              [](Json::Value& v) { v["items"][0u]["kind"] = "hurricane"; }, nullptr },
        { "kind is a number",            "items[0].kind",              [](Json::Value& v) { v["items"][0u]["kind"] = 3; }, nullptr },
        { "unknown falloff",             "items[0].region.falloff",    [](Json::Value& v) { v["items"][0u]["region"]["falloff"] = 3; }, nullptr },
        { "weeks_applied == lifetime",   "items[0].weeks_applied",     [](Json::Value& v) { v["items"][0u]["weeks_applied"] = v["items"][0u]["lifetime_weeks"]; }, nullptr },
        { "lifetime zero",               "items[0].lifetime_weeks",    [](Json::Value& v) { v["items"][0u]["lifetime_weeks"] = 0; }, nullptr },
        { "lifetime over max",           "items[0].lifetime_weeks",    [](Json::Value& v) { v["items"][0u]["lifetime_weeks"] = 14; }, nullptr },
        { "strength zero",               "items[0].strength",          [](Json::Value& v) { v["items"][0u]["strength"] = 0.0; }, nullptr },
        { "strength negative",           "items[0].strength",          [](Json::Value& v) { v["items"][0u]["strength"] = -0.5; }, nullptr },
        { "strength over max",           "items[0].strength",          [](Json::Value& v) { v["items"][0u]["strength"] = 1.5; }, nullptr },
        { "strength NaN",                "items[0].strength",          [](Json::Value& v) { v["items"][0u]["strength"] = std::numeric_limits<double>::quiet_NaN(); }, nullptr },
        { "cells unsorted",              "items[1].region.cells",      [](Json::Value& v) { v["items"][1u]["region"]["cells"][0u] = 31; }, nullptr },
        { "cells duplicated",            "items[1].region.cells",      [](Json::Value& v) { v["items"][1u]["region"]["cells"][1u] = 4; }, nullptr },
        { "cell index out of range",     "items[1].region.cells",      [](Json::Value& v) { v["items"][1u]["region"]["cells"][2u] = 1000; }, nullptr },
        { "cells empty",                 "items[1].region.cells",      [](Json::Value& v) { v["items"][1u]["region"]["cells"] = Json::Value(Json::arrayValue); }, nullptr },
        { "centre out of range",         "items[0].region.centre",     [](Json::Value& v) { v["items"][0u]["region"]["centre"] = 1000; }, nullptr },
        { "radius over max",             "items[0].region.radius",     [](Json::Value& v) { v["items"][0u]["region"]["radius"] = 33; }, nullptr },
        { "total cells over max",        "items[1].region.cells",      [](Json::Value&) {}, [](InfluenceRules& r) { r.maxSetCells = 2; } },
        { "falloff on a cell set",       "items[1].region.falloff",    [](Json::Value& v) { v["items"][1u]["region"]["falloff"] = 1; }, nullptr },
        { "missing strength",            "items[0].strength",          [](Json::Value& v) { v["items"][0u].removeMember("strength"); }, nullptr },
        { "wrong-typed strength",        "items[0].strength",          [](Json::Value& v) { v["items"][0u]["strength"] = "big"; }, nullptr },
        { "missing region",              "items[0].region",            [](Json::Value& v) { v["items"][0u].removeMember("region"); }, nullptr },
        { "bad region mode",             "items[0].region.mode",       [](Json::Value& v) { v["items"][0u]["region"]["mode"] = "ring"; }, nullptr },
        { "missing in_flight",           "items[0].in_flight",         [](Json::Value& v) { v["items"][0u].removeMember("in_flight"); }, nullptr },
        { "missing source",              "items[0].source",            [](Json::Value& v) { v["items"][0u].removeMember("source"); }, nullptr },
        { "missing next_id",             "next_id",                    [](Json::Value& v) { v.removeMember("next_id"); }, nullptr },
        { "items not an array",          "items",                      [](Json::Value& v) { v["items"] = 5; }, nullptr },
    };

    for (const Defect& d : defects)
    {
        SCOPED_TRACE(d.name);
        Fx f;
        Json::Value doc = ValidDoc(f);
        d.mutate(doc);
        InfluenceRules rules = f.rules;
        if (d.rules) { d.rules(rules); }

        // Pre-populated scratch state and book that must stay untouched.
        InfluenceBookState state;
        state.nextId = 99;
        InfluenceSavedItem keep;
        keep.id = 98;
        state.items.Reserve(1);
        state.items.Add(keep);
        InfluenceBook target;
        target.Add(MakeCircleDesc("storm", 5, 1), 1, rules, f.catalogue, kCells, true);
        const uint32_t revision = target.Revision();

        InfluenceCodecError err;
        EXPECT_FALSE(ValidateInfluences(doc, kCells, rules, f.catalogue, err));
        EXPECT_NE(std::string(err.key.AsCStr()).find(d.keyPart), std::string::npos) << "key was '" << err.key.AsCStr() << "'";
        EXPECT_GT(std::strlen(err.reason.AsCStr()), 0u);

        InfluenceCodecError err2;
        EXPECT_FALSE(DecodeInfluences(doc, kCells, rules, f.catalogue, state, err2));
        EXPECT_EQ(state.nextId, 99u);
        ASSERT_EQ(state.items.Size(), 1u);
        EXPECT_EQ(state.items[0].id, 98u);
        EXPECT_EQ(target.Count(), 1u);
        EXPECT_EQ(target.Revision(), revision);
    }
}

TEST(WeatherInfluenceSave, CatalogueMissingASavedKindFailsValidateNamingTheKind)
{
    Fx f;
    const Json::Value doc = ValidDoc(f);   // uses storm and wetter
    const InfluenceKindCatalogue reduced = CatalogueWithoutStorm();
    InfluenceCodecError err;
    EXPECT_FALSE(ValidateInfluences(doc, kCells, f.rules, reduced, err));
    EXPECT_NE(std::string(err.key.AsCStr()).find("kind"), std::string::npos);
    EXPECT_NE(std::string(err.reason.AsCStr()).find("storm"), std::string::npos);
}

TEST(WeatherInfluenceSave, RestoreRejectsAStateBeyondFixedStorageAndChangesNothing)
{
    Fx f;
    f.Add(MakeCircleDesc("storm", 5, 1));
    InfluenceBookState state;
    state.nextId = 500;
    state.items.Reserve(InfluenceBook::kMaxEntries + 1);
    for (uint32_t i = 0; i < InfluenceBook::kMaxEntries + 1; ++i)
    {
        InfluenceSavedItem it;
        it.id = i + 1;
        state.items.Add(it);
    }
    EXPECT_FALSE(f.book.Restore(state));
    EXPECT_EQ(f.book.Count(), 1u);
}
