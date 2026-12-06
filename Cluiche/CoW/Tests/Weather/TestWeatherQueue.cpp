// A4 WeatherModule Task 4: the Queue* API and ApplyEntry for the nine entry kinds (AC 19, 21, 22 and the forcing,
// region forcing, biome change, preset, state-replace and wind-clear kinds). Entries apply in arrival order at Capture,
// before the step latches its inputs. Biome change and clear-wind apply through WeatherSimulation::SetCellBiome and
// ClearWindOverrides; preset and state replace apply through ApplyEntry.
#include "WeatherParamTestKit.h"
#include <utility>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/WeatherPreset.h>

namespace
{
using namespace WeatherParamKit;
using Dia::Observation::Health::HealthStatus;
using Dia::Observation::Log::LogLevel;
using Draoi::HexWorld::Weather::ForcingKind;
using Draoi::HexWorld::Weather::WeatherForcing;

class WeatherQueueTest : public ParamStageTest
{
protected:
    void SetUp() override
    {
        ParamStageTest::SetUp();
        ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
    }
    static WeatherForcing Pressure(uint32_t cell, float value, uint16_t weeks = 2)
    {
        WeatherForcing f;
        f.kind = ForcingKind::PressureHold;
        f.cell = cell;
        f.value = value;
        f.weeksRemaining = weeks;
        return f;
    }
    uint32_t Forcings() const { const auto* s = stage.ReadableSim(); return s != nullptr ? s->ForcingCount() : 0; }
};
}

// ---- AC 19 ---------------------------------------------------------------------------------------------------------

TEST_F(WeatherQueueTest, ValidSetAppliesAtNextCaptureAndNotBefore)
{
    RefSim ref(Snapshot());
    ASSERT_TRUE(stage.QueueParameterSet("solar.cloud_albedo", 0.5f, err));
    EXPECT_EQ(1u, stage.QueueCount());
    EXPECT_FLOAT_EQ(0.4f, Snapshot().cloudAlbedo);   // not before Capture
    Step(0);
    EXPECT_EQ(0u, stage.QueueCount());
    EXPECT_FLOAT_EQ(0.5f, Snapshot().cloudAlbedo);
    ref.params.cloudAlbedo = 0.5f;   // and that same step already used it (the queue drains before LatchInputs)
    ref.Live(0);
    EXPECT_TRUE(Matches(ref));
}

TEST_F(WeatherQueueTest, ValidationDoesNotChangeTheParametersOrTheHash)
{
    const uint64_t hash = stage.ParametersHash();
    ASSERT_TRUE(stage.QueueParameterSet("solar.cloud_albedo", 0.5f, err));
    ASSERT_TRUE(stage.QueueParameterSet("solar.cloud_albedo", 0.55f, err));   // the probe was reverted, both validate
    EXPECT_EQ(hash, stage.ParametersHash());
    EXPECT_FLOAT_EQ(0.4f, Snapshot().cloudAlbedo);
}

TEST_F(WeatherQueueTest, InvalidSetReturnsFalseAtOnceNamingTheKeyAndQueuesNothing)
{
    EXPECT_FALSE(stage.QueueParameterSet("solar.cloud_albedo", 9.0f, err));   // out of range
    EXPECT_STREQ("solar.cloud_albedo", err.key);
    EXPECT_GT(strlen(err.reason), 0u);
    EXPECT_EQ(0u, stage.QueueCount());

    EXPECT_FALSE(stage.QueueParameterSet("no.such_key", 0.5f, err));          // unknown key
    EXPECT_STREQ("no.such_key", err.key);
    EXPECT_EQ(0u, stage.QueueCount());

    EXPECT_FALSE(stage.QueueParameterSet("influence.max_active", 64.5f, err));   // non-whole int
    EXPECT_STREQ("influence.max_active", err.key);

    EXPECT_FALSE(stage.QueueParameterSet("precipitation.snow_threshold", 0.9f, err));   // out of range (max 0.4)
    EXPECT_STREQ("precipitation.snow_threshold", err.key);
    EXPECT_EQ(0u, stage.QueueCount());
    EXPECT_TRUE(Health(HealthStatus::kOK));
}

TEST_F(WeatherQueueTest, SetOnAStageWithoutParametersIsRefusedNamingTheKey)
{
    CoW::Weather::WeatherStage bare;
    CoW::Weather::ParamError e;
    EXPECT_FALSE(bare.QueueParameterSet("solar.cloud_albedo", 0.5f, e));
    EXPECT_STREQ("solar.cloud_albedo", e.key);
}

TEST_F(WeatherQueueTest, TooLongKeyIsRefused)
{
    const std::string longKey(80, 'a');
    EXPECT_FALSE(stage.QueueParameterSet(longKey.c_str(), 0.5f, err));
    EXPECT_EQ(0u, stage.QueueCount());
}

// ---- AC 21 ---------------------------------------------------------------------------------------------------------

TEST_F(WeatherQueueTest, EntriesApplyInArrivalOrderBeforeTheStepCaptures)
{
    RefSim ref(Snapshot());
    ASSERT_TRUE(stage.QueueParameterSet("solar.cloud_albedo", 0.5f, err));
    ASSERT_TRUE(stage.QueueParameterSet("solar.cloud_albedo", 0.45f, err));
    ASSERT_TRUE(stage.QueueForcing(Pressure(5, 0.9f)));
    ASSERT_TRUE(stage.QueueParameterSet("solar.cloud_albedo", 0.55f, err));
    EXPECT_EQ(4u, stage.QueueCount());
    Step(0);
    EXPECT_FLOAT_EQ(0.55f, Snapshot().cloudAlbedo);   // the last set wins
    ref.params.cloudAlbedo = 0.55f;
    ASSERT_TRUE(ref.sim.AddForcing(Pressure(5, 0.9f)));
    ref.Live(0);
    EXPECT_TRUE(Matches(ref));
}

TEST_F(WeatherQueueTest, FullQueueRefusesTheNextEntryWarnsOnceAndDegrades)
{
    for (uint32_t i = 0; i < 128; ++i) { ASSERT_TRUE(stage.QueueClearWindOverrides()) << i; }
    EXPECT_EQ(128u, stage.QueueCount());
    EXPECT_FALSE(stage.QueueClearWindOverrides());
    EXPECT_EQ(1u, Log().Count(LogLevel::kWarning, "mutation queue full"));
    EXPECT_TRUE(Health(HealthStatus::kDegraded));
    EXPECT_EQ(Dia::Core::StringCRC("queue_full"), stage.GetHealth().reason);
    EXPECT_FALSE(stage.QueueParameterSet("solar.cloud_albedo", 0.5f, err));   // names the key, reason says full
    EXPECT_STREQ("solar.cloud_albedo", err.key);
    Step(0);
    EXPECT_EQ(0u, stage.QueueCount());
    EXPECT_NE(Dia::Core::StringCRC("queue_full"), stage.GetHealth().reason);   // the drain recovers (a no-provider
                                                                               // baseline Degraded may replace it)
    EXPECT_TRUE(stage.QueueClearWindOverrides());
}

TEST_F(WeatherQueueTest, SideStorePayloadsSurviveAFullQueueOfSlotEntries)
{
    // 128 slot-backed entries fill the queue; the 129th is refused and hands its slot back, so the ring never
    // overwrites a queued payload.
    for (uint32_t i = 0; i < 128; ++i)
    {
        CoW::Weather::WeatherPreset p;
        char label[32];
        snprintf(label, sizeof(label), "preset_%u", i);
        p.name.SetText(label);
        ASSERT_TRUE(stage.QueuePreset(std::move(p))) << i;
    }
    CoW::Weather::WeatherPreset extra;
    extra.name.SetText("refused");
    EXPECT_FALSE(stage.QueuePreset(std::move(extra)));
    Step(0);
    EXPECT_GE(Log().IndexOf("preset 'preset_0'"), 0);
    EXPECT_GE(Log().IndexOf("preset 'preset_127'"), 0);
    EXPECT_EQ(-1, Log().IndexOf("preset 'refused'"));
}

// ---- forcing, region forcing --------------------------------------------------------------------------------------

TEST_F(WeatherQueueTest, ForcingTakesEffectAtTheNextCapture)
{
    RefSim ref(Snapshot());
    ASSERT_TRUE(stage.QueueForcing(Pressure(9, 0.95f, 3)));
    EXPECT_EQ(0u, Forcings());   // not before Capture
    Step(0);
    ASSERT_TRUE(ref.sim.AddForcing(Pressure(9, 0.95f, 3)));
    ref.Live(0);
    EXPECT_TRUE(Matches(ref));
    EXPECT_EQ(1u, Forcings());   // 3 weeks, one committed
}

TEST_F(WeatherQueueTest, RegionForcingRegistersTheSortedCellSetAndForces)
{
    RefSim ref(Snapshot());
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    cells.Reserve(8);
    for (uint32_t c : { 9u, 3u, 1u, 3u, 2u }) { cells.Add(c);}   // unsorted with a duplicate
    ASSERT_TRUE(stage.QueueRegionForcing(Pressure(0, 0.9f, 2), cells));
    Step(0);

    Dia::Core::Containers::DynamicArray<uint32_t> sorted;
    sorted.Reserve(8);
    for (uint32_t c : { 1u, 2u, 3u, 9u }) { sorted.Add(c); }
    WeatherForcing f = Pressure(0, 0.9f, 2);
    f.cellSet = ref.sim.RegisterCellSet(sorted);
    ASSERT_NE(Draoi::HexWorld::Weather::kNoCellSet, f.cellSet);
    ASSERT_TRUE(ref.sim.AddForcing(f));
    ref.Live(0);
    EXPECT_TRUE(Matches(ref));
    EXPECT_EQ(1u, stage.ReadableSim()->CellSetCount());
}

TEST_F(WeatherQueueTest, RegionForcingWithNoCellsOrOutOfRangeCellsIsHandled)
{
    Dia::Core::Containers::DynamicArray<uint32_t> none;
    EXPECT_FALSE(stage.QueueRegionForcing(Pressure(0, 0.9f), none));
    EXPECT_EQ(0u, stage.QueueCount());

    Dia::Core::Containers::DynamicArray<uint32_t> far;
    far.Reserve(1);
    far.Add(100000u);
    ASSERT_TRUE(stage.QueueRegionForcing(Pressure(0, 0.9f), far));   // range is known only against the sim
    Step(0);
    EXPECT_GE(Log().Count(LogLevel::kWarning, "region forcing refused"), 1u);
    EXPECT_EQ(0u, Forcings());
}

// ---- the kinds that are drained and logged ------------------------------------------------------------------------

TEST_F(WeatherQueueTest, PresetAndStateReplaceAreDrainedInArrivalOrderAndLogged)
{
    CoW::Weather::WeatherPreset preset;
    preset.name.SetText("drought");
    ASSERT_TRUE(stage.QueuePreset(std::move(preset)));
    CoW::Weather::WeatherStateRecord record;
    record.cellCount = 48;   // an empty record does not fit the 48-cell sim: refused with a Warning (apply branch, task 18)
    ASSERT_TRUE(stage.QueueStateReplace(record));
    EXPECT_EQ(2u, stage.QueueCount());
    Step(0);
    EXPECT_EQ(0u, stage.QueueCount());
    const int a = Log().IndexOf("preset 'drought'");   // applied (Feature 6) or rejected: either way it is logged by name
    const int c = Log().IndexOf("state replace refused");
    EXPECT_GE(a, 0);
    EXPECT_GE(c, 0);
    EXPECT_LT(a, c);
    EXPECT_EQ(-1, Log().IndexOf("state replace drained"));   // the old "drained but not applied" Warning is gone
    EXPECT_TRUE(stage.IsReady());   // neither fails the stage
}

// ---- preset apply through the queue (A4 F6): applied, rejected atomically, pack handling ----------------------------

namespace
{
const char* kPresetSelectors = R"("selectors": {
    "water": { "op": "!=", "slot": "terrain", "field": "water_source", "value": 0 },
    "none":  { "op": ">=", "slot": "terrain", "field": "elevation", "value": 5.0 }
  })";

std::string PresetDoc(const char* name, const char* fills, const char* forcings, const char* selectors = kPresetSelectors)
{
    return std::string("{\"format\":\"draoi.weather_preset\",\"version\":1,\"name\":\"") + name + "\",\"season\":\"Winter\"," +
           selectors + ",\"fills\":[" + fills + "],\"forcings\":[" + forcings + "]}";
}

CoW::Weather::WeatherPreset LoadPreset(const std::string& text)
{
    CoW::Weather::WeatherPreset preset;
    Draoi::HexWorld::Weather::PresetError perr;
    EXPECT_TRUE(Draoi::HexWorld::Weather::LoadWeatherPreset(ParseJson(text), preset, perr))
        << perr.key.AsCStr() << ": " << perr.reason.AsCStr();
    return preset;
}

const char* kGoodFill = R"({"field":"moisture","value":0.9,"where":"water"})";
const char* kGoodForcing = R"({"kind":"PressureHold","where":"water","value":0.2,"weeks":3})";
const char* kEmptyFill = R"({"field":"moisture","value":0.9,"where":"none"})";

Json::Value AlbedoPack(double v)
{
    Json::Value pack(Json::objectValue);
    pack["format"] = "draoi.weather_params";
    pack["version"] = 1;
    pack["solar.cloud_albedo"] = v;
    return pack;
}
}

TEST_F(WeatherQueueTest, ValidPresetThroughTheQueueChangesTheSimAndLogsApplied)
{
    RefSim unchanged(Snapshot(), kSpinUpWeeks);
    unchanged.Live(0);
    ASSERT_TRUE(stage.QueuePreset(LoadPreset(PresetDoc("good", kGoodFill, kGoodForcing))));
    Step(0);
    EXPECT_EQ(1u, Log().Count(LogLevel::kInfo, "preset 'good' applied"));
    EXPECT_EQ(0u, Log().Count(LogLevel::kError, "preset 'good'"));
    EXPECT_GE(Forcings(), 1u);
    EXPECT_FALSE(Matches(unchanged)) << "the preset must be observable in the fields";
}

TEST_F(WeatherQueueTest, PresetSelectingNoCellsLeavesTheSimAndParametersUnchangedAndLogsAnError)
{
    RefSim unchanged(Snapshot(), kSpinUpWeeks);
    unchanged.Live(0);
    const uint64_t hash = stage.ParametersHash();
    CoW::Weather::WeatherPreset bad = LoadPreset(PresetDoc("bad", kEmptyFill, ""));
    bad.parameters = AlbedoPack(0.5);   // a pack on a doomed preset must not leak
    ASSERT_TRUE(stage.QueuePreset(std::move(bad)));
    Step(0);
    EXPECT_EQ(1u, Log().Count(LogLevel::kError, "preset 'bad' not applied"));
    EXPECT_EQ(0u, Log().Count(LogLevel::kInfo, "preset 'bad' applied"));
    EXPECT_EQ(0u, Forcings());
    EXPECT_TRUE(Matches(unchanged));
    EXPECT_EQ(hash, stage.ParametersHash());
    EXPECT_FLOAT_EQ(0.4f, Snapshot().cloudAlbedo);
    EXPECT_TRUE(stage.IsReady());
}

TEST_F(WeatherQueueTest, PresetPackAppliesOnSuccess)
{
    CoW::Weather::WeatherPreset good = LoadPreset(PresetDoc("pack_ok", kGoodFill, kGoodForcing));
    good.parameters = AlbedoPack(0.5);
    ASSERT_TRUE(stage.QueuePreset(std::move(good)));
    Step(0);
    EXPECT_EQ(1u, Log().Count(LogLevel::kInfo, "preset 'pack_ok' applied"));
    EXPECT_FLOAT_EQ(0.5f, Snapshot().cloudAlbedo);
}

TEST_F(WeatherQueueTest, PresetWithARejectedPackIsNotApplied)
{
    RefSim unchanged(Snapshot(), kSpinUpWeeks);
    unchanged.Live(0);
    CoW::Weather::WeatherPreset p = LoadPreset(PresetDoc("pack_bad", kGoodFill, kGoodForcing));
    p.parameters = AlbedoPack(0.5);
    p.parameters["format"] = "not.a.weather_pack";   // a wrong envelope refuses the whole pack (out-of-range values clamp instead)
    ASSERT_TRUE(stage.QueuePreset(std::move(p)));
    Step(0);
    EXPECT_EQ(1u, Log().Count(LogLevel::kError, "preset 'pack_bad' not applied"));
    EXPECT_EQ(0u, Forcings());
    EXPECT_TRUE(Matches(unchanged));
    EXPECT_FLOAT_EQ(0.4f, Snapshot().cloudAlbedo);
}

TEST_F(WeatherQueueTest, PresetSelectorsCanUseBiomeIndex)
{
    // The stage resolves biome.index (and biome.tag.*) against the sim's terrain, not only elevation/latitude/water.
    Draoi::HexWorld::WorldCellFields vocab;
    Draoi::HexWorld::Weather::RegisterPresetFieldVocabulary(vocab);
    Draoi::HexWorld::FieldReader zero{};
    zero.getFloat = [](const void*, uint32_t) { return 0.0f; };
    vocab.Register(Dia::Core::StringCRC("biome"), Dia::Core::StringCRC("index"), zero);
    const char* selectors = R"("selectors": { "any": { "op": ">=", "slot": "biome", "field": "index", "value": 0 } })";
    CoW::Weather::WeatherPreset preset;
    Draoi::HexWorld::Weather::PresetError perr;
    ASSERT_TRUE(Draoi::HexWorld::Weather::LoadWeatherPreset(
        ParseJson(PresetDoc("by_biome", R"({"field":"moisture","value":0.9,"where":"any"})", "", selectors)), vocab, preset, perr))
        << perr.key.AsCStr() << ": " << perr.reason.AsCStr();
    ASSERT_TRUE(stage.QueuePreset(std::move(preset)));
    Step(0);
    EXPECT_EQ(1u, Log().Count(LogLevel::kInfo, "preset 'by_biome' applied"));
    EXPECT_EQ(0u, Log().Count(LogLevel::kError, "preset 'by_biome'"));
}

// ---- biome change and clear-wind take effect at the next Capture ---------------------------------------------------

TEST_F(WeatherQueueTest, BiomeChangeTakesEffectAtTheNextCapture)
{
    RefSim unchanged(Snapshot(), kSpinUpWeeks);
    RefSim changed(Snapshot(), kSpinUpWeeks);
    ASSERT_TRUE(changed.sim.SetCellBiome(4, 7));
    unchanged.Live(0);
    changed.Live(0);
    ASSERT_TRUE(stage.QueueBiomeChange(4, 7));
    EXPECT_EQ(1u, stage.QueueCount());
    Step(0);
    EXPECT_EQ(0u, stage.QueueCount());
    EXPECT_TRUE(Matches(changed));
    EXPECT_FALSE(Matches(unchanged)) << "the biome change must be observable in the fields";
    EXPECT_EQ(0u, Log().Count(LogLevel::kWarning, "biome change"));
}

TEST_F(WeatherQueueTest, BiomeChangeOutOfRangeLogsAWarningAndChangesNothing)
{
    RefSim unchanged(Snapshot(), kSpinUpWeeks);
    unchanged.Live(0);
    ASSERT_TRUE(stage.QueueBiomeChange(100000u, 7));
    Step(0);
    EXPECT_GE(Log().Count(LogLevel::kWarning, "biome change for cell 100000 refused"), 1u);
    EXPECT_TRUE(Matches(unchanged));
}

TEST_F(WeatherQueueTest, ClearWindOverridesTakesEffectAtTheNextCapture)
{
    WeatherForcing wind;
    wind.kind = ForcingKind::WindOverride;
    wind.cell = 9;
    wind.value = 1.0f;
    wind.value2 = 0.9f;
    wind.weeksRemaining = 0;   // until cleared
    ASSERT_TRUE(stage.QueueForcing(wind));
    ASSERT_TRUE(stage.QueueForcing(Pressure(5, 0.9f, 5)));
    Step(0);
    ASSERT_EQ(2u, Forcings());

    ASSERT_TRUE(stage.QueueClearWindOverrides());
    Step(1);
    EXPECT_EQ(1u, Forcings()) << "the wind override is gone, the pressure hold stays";

    RefSim ref(Snapshot(), kSpinUpWeeks);
    ASSERT_TRUE(ref.sim.AddForcing(wind));
    ASSERT_TRUE(ref.sim.AddForcing(Pressure(5, 0.9f, 5)));
    ref.Live(0);
    ref.sim.ClearWindOverrides();
    ref.Live(1);
    EXPECT_TRUE(Matches(ref));
}

TEST_F(WeatherQueueTest, ForcingDoesNotChangeWhatAReaderSeesUntilCommit)
{
    Step(0);
    RefSim before(Snapshot(), kSpinUpWeeks);
    before.Live(0);
    ASSERT_TRUE(Matches(before));
    ASSERT_TRUE(stage.QueueForcing(Pressure(9, 0.95f, 3)));
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(CoW::kDaysPerWeek));
    stage.Run(exec);
    EXPECT_TRUE(Matches(before));   // committed fields are unchanged between Capture/Run and Commit
    stage.Commit();
    EXPECT_FALSE(Matches(before));
}
