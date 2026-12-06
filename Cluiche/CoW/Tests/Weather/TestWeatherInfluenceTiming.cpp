// A4 weather-influence Task 17: the stage's influence book and its externally visible timing (ACs 28-33). Two stages run
// the same world in lockstep: `a` takes influences, `b` is the untouched control.
// Skipped with a note (paths not hookable yet): the preset-load clear and the state-import-with-other-dimensions clear.
#include <gtest/gtest.h>

#include <string.h>
#include <memory>
#include <string>
#include <vector>

#include <DiaDeferredStep/DeferredStepScheduler.h>
#include <DiaDeferredStep/IDeferredStep.h>
#include <DiaDeferredStep/Testing/ManualStepLauncher.h>
#include <DiaObservation/Log/ISink.h>
#include <DiaObservation/Log/LogEntry.h>
#include <DiaObservation/Log/Logger.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <Shared/CoWCalendar.h>
#include <Shared/Weather/WeatherStage.h>

#include "WeatherTestWorld.h"

namespace
{
using CoW::Weather::WeatherStage;
using Draoi::HexWorld::Weather::InfluenceInfo;
using Draoi::HexWorld::Weather::InfluenceRejectReason;
using Draoi::HexWorld::Weather::InfluenceState;
using Draoi::HexWorld::Weather::WeatherTerrain;
namespace WT = Draoi::HexWorld::Weather::Testing;

constexpr uint32_t kSpinUpWeeks = 6;
constexpr uint32_t kCellCount = 48;   // 8 x 6

class FakeWorldSource : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, WeatherTerrain& terrain) override
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 2;
        o.latitudeRamp = true;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(8, 6, o), terrain);
        view.present = true;
        view.width = 8;
        view.height = 6;
        return true;
    }
};

struct FakeHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

class TextSource : public CoW::Weather::IWeatherSidecarSource
{
public:
    explicit TextSource(const std::string& t) : text(t) {}
    bool Read(std::string& out, std::string&) override { out = text; return true; }
    std::string text;
};

const char* kKindsData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"impulse\",\"pressure\":-0.3,\"moisture\":0.2},"
    "{\"id\":\"warmer\",\"name\":\"Warmer\",\"mode\":\"sustained\",\"temperature\":0.1},"
    "{\"id\":\"wetter\",\"name\":\"Wetter\",\"mode\":\"sustained\",\"moisture\":0.15,\"water\":1.0}]}";
const char* kKindsBadData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"storm\",\"name\":\"Storm\",\"mode\":\"sideways\",\"pressure\":-0.3}]}";
const char* kKindsSidecar =
    "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
    "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}";

class InfoSink : public Dia::Observation::Log::ISink
{
public:
    void OnLogEntry(const Dia::Observation::Log::LogEntry& e) override
    {
        if (e.level == Dia::Observation::Log::LogLevel::kInfo && strstr(e.message, "influence book cleared") != nullptr) { ++cleared; }
    }
    const char* GetName() const override { return "InfluenceTimingSink"; }
    unsigned cleared = 0;
};

struct Rig
{
    explicit Rig(const char* kindsData = kKindsData)
    {
        stage.SetWorldSource(&source);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(kSpinUpWeeks);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(WeatherStage::LaunchMode::kManual);
        TextSource data(kindsData), sidecar(kKindsSidecar);
        loaded = stage.LoadInfluenceKinds(data, sidecar, "influence_kinds.json");
        stage.Start();
    }
    ~Rig() { stage.Stop(); }
    void SpinUp(uint32_t revision)
    {
        stage.OnWorldComplete(revision);
        while (stage.RunNextJob()) {}
        stage.Update();
    }
    void Capture(uint64_t day) { stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day)); }
    void Step(uint64_t day)
    {
        Capture(day);
        stage.Run(exec);
        stage.Commit();
    }
    uint32_t Count() const
    {
        Dia::Core::Containers::DynamicArray<InfluenceInfo> list;
        stage.ListInfluences(list);
        return list.Size();
    }
    InfluenceInfo First() const
    {
        Dia::Core::Containers::DynamicArray<InfluenceInfo> list;
        stage.ListInfluences(list);
        return list.Size() > 0 ? list[0] : InfluenceInfo();
    }
    bool Loaded() const { return loaded; }

    FakeWorldSource source;
    FakeHold hold;
    WeatherStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    bool loaded = false;
};

bool SameCommitted(const Rig& x, const Rig& y)
{
    const CoW::Weather::WeatherSnapshot a = x.stage.GetSnapshot();
    const CoW::Weather::WeatherSnapshot b = y.stage.GetSnapshot();
    return a.fields != nullptr && b.fields != nullptr && WT::SameFields(*a.fields, *b.fields);
}

Draoi::HexWorld::Weather::InfluenceDesc Warmer(uint16_t lifetime = 4)
{
    return WT::MakeCircleDesc("warmer", 20, 3, 0.9f, lifetime);
}

class WeatherInfluenceTimingTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.RegisterThreadBuffer();
        l.RegisterSink(&sink);
        a.SpinUp(1);
        b.SpinUp(1);
        ASSERT_TRUE(a.stage.IsReadyForRevision(1));
        ASSERT_TRUE(b.stage.IsReadyForRevision(1));
        ASSERT_TRUE(SameCommitted(a, b));
    }
    void TearDown() override
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterSink(&sink);
        l.UnregisterThreadBuffer();
    }
    unsigned Cleared()
    {
        Dia::Observation::Log::Logger::Instance().FlushSync();
        return sink.cleared;
    }
    InfoSink sink;
    Rig a;
    Rig b;
};
}

// AC 28
TEST_F(WeatherInfluenceTimingTest, AddedBetweenKicksIsPendingThenAffectsThatStepAndShowsOnlyAfterCommit)
{
    const auto added = a.stage.AddInfluence(Warmer());
    ASSERT_TRUE(added.Ok());
    EXPECT_EQ(InfluenceState::Pending, a.First().state);
    EXPECT_EQ(0u, a.First().weeksApplied);

    a.Capture(0);
    b.Capture(0);
    EXPECT_EQ(InfluenceState::InFlight, a.First().state);
    a.stage.Run(a.exec);
    b.stage.Run(b.exec);
    EXPECT_TRUE(SameCommitted(a, b)) << "committed state must not show the influence before Commit";
    a.stage.Commit();
    b.stage.Commit();
    EXPECT_FALSE(SameCommitted(a, b)) << "the influence must affect the step it was latched for";
    EXPECT_EQ(1u, a.First().weeksApplied);
    EXPECT_NE(InfluenceState::Pending, a.First().state);
}

// AC 29
TEST_F(WeatherInfluenceTimingTest, AddedWhileAStepIsInFlightChangesTheNextStepNotThisOne)
{
    a.Capture(0);
    b.Capture(0);
    ASSERT_TRUE(a.stage.AddInfluence(Warmer()).Ok());
    a.stage.Run(a.exec);
    b.stage.Run(b.exec);
    a.stage.Commit();
    b.stage.Commit();
    EXPECT_TRUE(SameCommitted(a, b));
    EXPECT_EQ(InfluenceState::Pending, a.First().state);
    EXPECT_EQ(0u, a.First().weeksApplied) << "an influence latched by no step is not aged";

    a.Step(7);
    b.Step(7);
    EXPECT_FALSE(SameCommitted(a, b));
}

// AC 30
TEST_F(WeatherInfluenceTimingTest, RemovedWhileInFlightActsOnThatStepOnlyAndNeverAgain)
{
    Rig once;   // reference: the same influence with a one-week lifetime acts exactly once
    once.SpinUp(1);
    ASSERT_TRUE(once.stage.AddInfluence(Warmer(1)).Ok());
    once.Step(0);
    ASSERT_EQ(0u, once.Count());

    const auto added = a.stage.AddInfluence(Warmer());
    ASSERT_TRUE(added.Ok());
    a.Capture(0);
    EXPECT_TRUE(a.stage.RemoveInfluence(added.id));
    a.stage.Run(a.exec);
    a.stage.Commit();
    EXPECT_TRUE(SameCommitted(a, once)) << "the removed influence still acted on the step that latched it";
    EXPECT_EQ(0u, a.Count());

    a.Step(7);
    once.Step(7);
    EXPECT_TRUE(SameCommitted(a, once)) << "no later step is affected";
    EXPECT_FALSE(a.stage.RemoveInfluence(added.id));
}

// AC 31
TEST_F(WeatherInfluenceTimingTest, DiscardedStepAgesAndAppliesNothing)
{
    ASSERT_TRUE(a.stage.AddInfluence(Warmer()).Ok());
    a.Capture(0);
    a.stage.OnWorldFailed();   // the step is dropped without a new revision: the book survives
    a.stage.Run(a.exec);
    a.stage.Commit();
    ASSERT_EQ(1u, a.Count());
    EXPECT_EQ(0u, a.First().weeksApplied);
    EXPECT_NE(InfluenceState::Pending, a.First().state) << "latched but never applied";
}

TEST_F(WeatherInfluenceTimingTest, WorldRegeneratedMidStepClearsTheBookAndAppliesNothing)
{
    ASSERT_TRUE(a.stage.AddInfluence(Warmer()).Ok());
    a.Capture(0);
    a.stage.OnWorldComplete(2);
    a.stage.Run(a.exec);
    a.stage.Commit();
    EXPECT_EQ(0u, a.Count());
    EXPECT_EQ(1u, Cleared());
}

// AC 32
TEST_F(WeatherInfluenceTimingTest, NewWorldRevisionClearsTheBookWithOneInfoLog)
{
    ASSERT_TRUE(a.stage.AddInfluence(Warmer()).Ok());
    ASSERT_TRUE(a.stage.AddInfluence(WT::MakeCircleDesc("wetter", 10, 2)).Ok());
    const uint32_t before = a.stage.GetInfluenceRevision();
    a.stage.OnWorldComplete(2);
    EXPECT_EQ(0u, a.Count());
    EXPECT_NE(before, a.stage.GetInfluenceRevision());
    EXPECT_EQ(1u, Cleared());
}

TEST_F(WeatherInfluenceTimingTest, ReannouncingTheSameRevisionLeavesTheBook)
{
    ASSERT_TRUE(a.stage.AddInfluence(Warmer()).Ok());
    a.stage.OnWorldComplete(1);
    EXPECT_EQ(1u, a.Count());
    EXPECT_EQ(0u, Cleared());
}

// AC 33
TEST_F(WeatherInfluenceTimingTest, RevisionChangesOnAddRemoveLatchAgeClearAndNothingElse)
{
    uint32_t rev = a.stage.GetInfluenceRevision();
    auto changed = [&]() { const uint32_t now = a.stage.GetInfluenceRevision(); const bool c = now != rev; rev = now; return c; };

    const auto added = a.stage.AddInfluence(Warmer());
    ASSERT_TRUE(added.Ok());
    EXPECT_TRUE(changed());

    EXPECT_FALSE(a.stage.AddInfluence(WT::MakeCircleDesc("nonesuch", 20, 3)).Ok());   // rejected: no change
    EXPECT_FALSE(changed());
    Dia::Core::Containers::DynamicArray<InfluenceInfo> list;
    a.stage.ListInfluences(list);
    a.stage.QueueClearWindOverrides();
    EXPECT_FALSE(changed()) << "list and queue calls leave the revision alone";

    a.Capture(0);
    EXPECT_TRUE(changed()) << "latch";
    a.stage.Run(a.exec);
    EXPECT_FALSE(changed());
    a.stage.Commit();
    EXPECT_TRUE(changed()) << "age";

    EXPECT_TRUE(a.stage.RemoveInfluence(added.id));
    EXPECT_TRUE(changed());
    EXPECT_FALSE(a.stage.RemoveInfluence(added.id));
    EXPECT_FALSE(changed());

    ASSERT_TRUE(a.stage.AddInfluence(Warmer()).Ok());
    changed();
    a.stage.OnWorldComplete(2);
    EXPECT_TRUE(changed()) << "clear";
}

TEST(WeatherInfluenceTiming, AddInfluenceIsNotReadyBeforeAWorldAndChangesNothing)
{
    Rig rig;
    ASSERT_TRUE(rig.Loaded());
    const uint32_t rev = rig.stage.GetInfluenceRevision();
    const auto result = rig.stage.AddInfluence(Warmer());
    EXPECT_FALSE(result.Ok());
    EXPECT_EQ(InfluenceRejectReason::NotReady, result.reason);
    EXPECT_EQ(rev, rig.stage.GetInfluenceRevision());
    EXPECT_EQ(0u, rig.Count());
}

TEST(WeatherInfluenceTiming, BadKindsFileFailsTheStageAndItNeverBecomesReady)
{
    Rig rig(kKindsBadData);
    EXPECT_FALSE(rig.Loaded());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kFailing, rig.stage.GetHealth().status);
    rig.SpinUp(1);
    EXPECT_FALSE(rig.stage.IsReady());
    EXPECT_EQ(InfluenceRejectReason::NotReady, rig.stage.AddInfluence(Warmer()).reason);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Task 21 (old Task 13), AC 35: a Capture at key N applied at N+k through the DiaDeferredStep scheduler (ManualStepLauncher)
// equals a synchronous Capture / Run / Commit loop bit for bit over 52 weeks, with influences added between kicks and while a
// step is in flight.
// ---------------------------------------------------------------------------------------------------------------------------

namespace
{
using Draoi::HexWorld::Weather::InfluenceDesc;
using Draoi::HexWorld::Weather::InfluenceFalloff;

// IDeferredStep over a WeatherStage: Capture takes the key set by the test, Apply is the stage's Commit.
class StageStep : public Dia::DeferredStep::IDeferredStep
{
public:
    explicit StageStep(WeatherStage& stage) : mStage(stage) {}
    void Capture() override { mStage.Capture(key); }
    void Run(Dia::ParallelExecutor::IParallelExecutor& executor) override { mStage.Run(executor); }
    void Apply() override { mStage.Commit(); ++applies; }
    uint32_t GetPendingVersion() const override { return 1; }
    void SerializePending(Dia::SaveGame::SaveContext&) const override {}
    void DeserializePending(Dia::SaveGame::LoadContext&) override {}
    Dia::DeferredStep::StepKey key = 0;
    uint32_t applies = 0;

private:
    WeatherStage& mStage;
};

// The influences added for week w (cells < 48 on the 8 x 6 world).
void AddsForWeek(uint32_t w, std::vector<InfluenceDesc>& out)
{
    out.clear();
    if (w % 4 == 0)
        out.push_back(WT::MakeCircleDesc("storm", (w * 5 + 7) % 48, 2, 0.8f, static_cast<uint16_t>(1 + w % 3), InfluenceFalloff::Smooth));
    if (w % 3 == 1)
        out.push_back(WT::MakeCircleDesc("wetter", (w * 7 + 2) % 48, 2, 0.6f, 5, InfluenceFalloff::Linear));
    if (w % 7 == 3)
        out.push_back(WT::MakeSetDesc("wetter", { (w + 1) % 48, (w + 9) % 48, (w + 17) % 48, (w + 25) % 48 }, 0.7f, 4));
    if (w == 2)
        out.push_back(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 13, InfluenceFalloff::Smooth));
    if (w == 11)
        out.push_back(WT::MakeCircleDesc("storm", 20, 0, 1.0f, 2, InfluenceFalloff::None));
}

struct FieldsTrace
{
    std::vector<std::unique_ptr<Draoi::HexWorld::Weather::WeatherFields>> weeks;
    void Record(const Rig& r)
    {
        const CoW::Weather::WeatherSnapshot s = r.stage.GetSnapshot();
        ASSERT_NE(s.fields, nullptr);
        weeks.emplace_back(new Draoi::HexWorld::Weather::WeatherFields());
        WT::CloneFields(*s.fields, *weeks.back());
    }
};
}

TEST(WeatherInfluenceDeferred, ApplyAtKeyNPlusKEqualsTheSynchronousStepOverFiftyTwoWeeksWithInfluencesAddedBetweenKicks)
{
    constexpr uint32_t kWeeks = 52;
    constexpr uint64_t kApplyAfter = 3;   // k: apply 3 days after the kick; the next kick is 7 days after the previous one

    Rig sync;
    Rig deferred;
    sync.SpinUp(1);
    deferred.SpinUp(1);
    ASSERT_TRUE(sync.stage.IsReadyForRevision(1));
    ASSERT_TRUE(deferred.stage.IsReadyForRevision(1));
    ASSERT_TRUE(SameCommitted(sync, deferred));

    // Synchronous reference.
    FieldsTrace syncTrace;
    std::vector<InfluenceDesc> adds;
    for (uint32_t w = 0; w < kWeeks; ++w)
    {
        AddsForWeek(w, adds);
        for (const InfluenceDesc& d : adds) { ASSERT_TRUE(sync.stage.AddInfluence(d).Ok()) << w; }
        sync.Step(static_cast<uint64_t>(w) * 7);
        syncTrace.Record(sync);
    }

    // Deferred: a real scheduler over the manual launcher. Even weeks add during the previous step's flight (kick + 1), odd
    // weeks add on the idle day before the kick (kick - 1).
    Dia::DeferredStep::Testing::ManualStepLauncher launcher;
    Dia::DeferredStep::DeferredStepScheduler scheduler(launcher);
    StageStep step(deferred.stage);
    const Dia::Core::StringCRC channel("weather");
    ASSERT_TRUE(scheduler.Register(channel, step));

    FieldsTrace deferredTrace;
    const uint64_t lastDay = static_cast<uint64_t>(kWeeks) * 7 + kApplyAfter;
    uint32_t addedWeeks = 0;
    uint32_t kicked = 0;
    for (uint64_t day = 0; day <= lastDay; ++day)
    {
        // Adds for week w, scheduled by day.
        for (uint32_t w = 0; w < kWeeks; ++w)
        {
            const uint64_t kickDay = static_cast<uint64_t>(w) * 7;
            const uint64_t addDay = (w == 0) ? 0 : (w % 2 == 0 ? kickDay - 6 : kickDay - 1);
            if (day != addDay) continue;
            AddsForWeek(w, adds);
            for (const InfluenceDesc& d : adds) { ASSERT_TRUE(deferred.stage.AddInfluence(d).Ok()) << w; }
            ++addedWeeks;
        }
        const uint32_t appliesBefore = step.applies;
        scheduler.Tick(static_cast<Dia::DeferredStep::StepKey>(day));
        if (step.applies != appliesBefore) { deferredTrace.Record(deferred); }
        if (day % 7 == 0 && kicked < kWeeks)
        {
            step.key = static_cast<Dia::DeferredStep::StepKey>(day);
            ASSERT_EQ(Dia::DeferredStep::KickResult::kLaunched,
                      scheduler.Kick(channel, static_cast<Dia::DeferredStep::StepKey>(day),
                                     static_cast<Dia::DeferredStep::StepKey>(day + kApplyAfter)));
            ++kicked;
            if (day % 14 == 0) { launcher.CompleteNext(); }   // some steps finish early, the rest run at the stall on apply
        }
    }
    scheduler.Unregister(channel);

    ASSERT_EQ(kWeeks, addedWeeks);
    ASSERT_EQ(kWeeks, step.applies);
    ASSERT_EQ(syncTrace.weeks.size(), deferredTrace.weeks.size());
    for (size_t w = 0; w < syncTrace.weeks.size(); ++w)
    {
        EXPECT_TRUE(WT::SameFields(*syncTrace.weeks[w], *deferredTrace.weeks[w])) << "week " << w;
    }
    EXPECT_TRUE(SameCommitted(sync, deferred));

    // The books agree too: same ids, same ages.
    Dia::Core::Containers::DynamicArray<InfluenceInfo> a, b;
    sync.stage.ListInfluences(a);
    deferred.stage.ListInfluences(b);
    ASSERT_EQ(a.Size(), b.Size());
    for (uint32_t i = 0; i < a.Size(); ++i)
    {
        EXPECT_EQ(a[i].id, b[i].id);
        EXPECT_EQ(a[i].weeksApplied, b[i].weeksApplied);
    }
    EXPECT_EQ(sync.stage.GetInfluenceRevision(), deferred.stage.GetInfluenceRevision());
}
