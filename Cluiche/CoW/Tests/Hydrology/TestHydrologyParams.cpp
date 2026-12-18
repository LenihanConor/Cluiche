// Hydrology F3 Task 13: the parameter lifecycle of the HydrologyStage (ACs 47 to 49, 51, 52). Strict load of the shipped sidecar
// through ParamBinding<HydrologyParameters>, queued sets / packs / reloads applied at Capture, biome edits at the next Capture.
// Init-only refusal and the deferred-key warning (Task 14, ACs 66 and 68) are at the end of the file.
#include "HydrologyStageTestFixture.h"

#include <World/Hydrology/HydrologyParameterRules.h>
#include <World/Hydrology/HydrologyParameterStore.h>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;
using CoW::Hydrology::ParamError;

constexpr const char* kShippedSidecar = "Cluiche/Assets/CoW/Global/Hydrology/hydro_parameters.schema.json";
constexpr const char* kPackHead = "{\"format\":\"draoi.hydro_params\",\"version\":1,";

std::string ReadShippedSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / kShippedSidecar;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ADD_FAILURE() << "hydrology sidecar not found";
    return std::string();
}

const std::string& SidecarText() { static const std::string text = ReadShippedSidecar(); return text; }

Json::Value ParseJson(const std::string& text)
{
    Json::Value v;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(text);
    EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
    return v;
}

std::string DumpJson(const Json::Value& v)
{
    Json::StreamWriterBuilder w;
    w["indentation"] = "";
    return Json::writeString(w, v);
}

Json::Value Sidecar() { return ParseJson(SidecarText()); }

// The entry of `doc` with this key (null when absent).
Json::Value* FindEntry(Json::Value& doc, const char* key)
{
    for (Json::Value& e : doc["entries"])
    {
        if (e["key"].asString() == key) { return &e; }
    }
    return nullptr;
}

// Serves the sidecar text and counts every read (AC 52). `fail` makes the next reads fail like a missing file.
class CountingSource : public CoW::Hydrology::IHydrologySidecarSource
{
public:
    explicit CountingSource(const std::string& t = SidecarText()) : text(t) {}
    bool Read(std::string& out, std::string& error) override
    {
        ++reads;
        if (fail) { error = "cannot read hydro_parameters.schema.json (test)"; return false; }
        out = text;
        return true;
    }
    std::string text;
    bool fail = false;
    uint32_t reads = 0;
};

class HydrologyParamsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        stage.SetSidecarSource(&sidecar);
        stage.SetPublishSeam([this](uint64_t) { ++published; });
        stage.Start();
    }
    void TearDown() override { stage.Stop(); }
    bool Load() { return stage.LoadParameters(err); }
    void SpinUp(uint32_t revision)
    {
        stage.OnWorldComplete(revision);
        stage.Update();
    }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    HydrologyParameters Live() const
    {
        HydrologyParameters p;
        stage.Parameters().Snapshot(p);
        return p;
    }
    bool Health(HealthStatus status) const { return stage.GetHealth().status == status; }
    static uint64_t Day(uint32_t week) { return static_cast<uint64_t>(week) * CoW::kDaysPerWeek; }

    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    FakeWorldSource source;
    FakeHold hold;
    FakeView view;
    CountingSource sidecar;
    HydrologyStage stage;
    ParamError err;
    Dia::ParallelExecutor::SerialExecutor exec;
    uint32_t published = 0;
};

// ---- AC 47: every fault is Failing kParamLoadFailed naming the dotted key, never ready, never steps, no fallback ----------

TEST_F(HydrologyParamsTest, MissingSidecarFailsTheStageNamingTheSidecar)
{
    sidecar.fail = true;
    EXPECT_FALSE(Load());
    EXPECT_STREQ("sidecar", err.key);
    EXPECT_TRUE(Health(HealthStatus::kFailing));
    EXPECT_EQ(StringCRC("sidecar"), stage.GetHealth().reason);
    EXPECT_EQ(static_cast<uint32_t>(CoW::Hydrology::CauseCode::kParamLoadFailed), stage.GetCauseCode());
    EXPECT_FALSE(stage.Parameters().IsLoaded());
    EXPECT_GE(log.Errors("sidecar"), 1u);
}

TEST_F(HydrologyParamsTest, FaultedStageNeverBecomesReadyAndNeverSteps)
{
    sidecar.fail = true;
    ASSERT_FALSE(Load());
    SpinUp(1);
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(nullptr, stage.CommittedSim());
    Step(0);
    EXPECT_EQ(0u, published);
    EXPECT_TRUE(Health(HealthStatus::kFailing));   // a new world did not clear it
    EXPECT_EQ(static_cast<uint32_t>(CoW::Hydrology::CauseCode::kParamLoadFailed), stage.GetCauseCode());
}

TEST_F(HydrologyParamsTest, BadDefaultNamesItsDottedKey)
{
    Json::Value doc = Sidecar();
    Json::Value* entry = FindEntry(doc, "freeze.rate");
    ASSERT_NE(nullptr, entry);
    (*entry)["default"] = 7.0;   // the range is 0..1
    sidecar.text = DumpJson(doc);
    EXPECT_FALSE(Load());
    EXPECT_STREQ("freeze.rate", err.key);
    EXPECT_TRUE(Health(HealthStatus::kFailing));
    EXPECT_EQ(static_cast<uint32_t>(CoW::Hydrology::CauseCode::kParamLoadFailed), stage.GetCauseCode());
    EXPECT_GE(log.Errors("freeze.rate"), 1u);
    EXPECT_FALSE(stage.Parameters().IsLoaded());
}

TEST_F(HydrologyParamsTest, ViolatedConstraintFailsTheLoadNamingAKey)
{
    Json::Value doc = Sidecar();
    Json::Value* floorEntry = FindEntry(doc, "routing.release_floor");
    Json::Value* ceilEntry = FindEntry(doc, "routing.release_ceil");
    ASSERT_NE(nullptr, floorEntry);
    ASSERT_NE(nullptr, ceilEntry);
    (*floorEntry)["default"] = (*ceilEntry)["max"].asDouble();   // floor <= ceil is a sidecar constraint
    (*ceilEntry)["default"] = (*ceilEntry)["min"].asDouble();
    ASSERT_GT((*floorEntry)["default"].asDouble(), (*ceilEntry)["default"].asDouble()) << "the test needs floor > ceil";
    sidecar.text = DumpJson(doc);
    EXPECT_FALSE(Load());
    EXPECT_NE('\0', err.key[0]);
    EXPECT_TRUE(Health(HealthStatus::kFailing));
    EXPECT_EQ(static_cast<uint32_t>(CoW::Hydrology::CauseCode::kParamLoadFailed), stage.GetCauseCode());
    EXPECT_GE(log.Errors(err.key), 1u);
}

TEST_F(HydrologyParamsTest, UnknownFormatFailsTheLoadNamingTheFormatField)
{
    Json::Value doc = Sidecar();
    doc["format"] = "dia.not_a_schema";
    sidecar.text = DumpJson(doc);
    EXPECT_FALSE(Load());
    EXPECT_STREQ("format", err.key);
    EXPECT_TRUE(Health(HealthStatus::kFailing));
    EXPECT_EQ(static_cast<uint32_t>(CoW::Hydrology::CauseCode::kParamLoadFailed), stage.GetCauseCode());
}

TEST_F(HydrologyParamsTest, BoundKeyMissingFromTheSidecarNamesTheKey)
{
    Json::Value doc = Sidecar();
    Json::Value kept(Json::arrayValue);
    for (const Json::Value& e : doc["entries"]) { if (e["key"].asString() != "soil.gw_capacity") { kept.append(e); } }
    doc["entries"] = kept;
    sidecar.text = DumpJson(doc);
    EXPECT_FALSE(Load());
    EXPECT_STREQ("soil.gw_capacity", err.key);
    EXPECT_TRUE(Health(HealthStatus::kFailing));
}

TEST_F(HydrologyParamsTest, SidecarKeyWithNoBindingNamesTheKey)
{
    Json::Value doc = Sidecar();
    Json::Value extra = *FindEntry(doc, "freeze.rate");
    extra["key"] = "freeze.not_bound";
    extra["label"] = "freeze.not_bound";
    doc["entries"].append(extra);
    sidecar.text = DumpJson(doc);
    EXPECT_FALSE(Load());
    EXPECT_STREQ("freeze.not_bound", err.key);
    EXPECT_TRUE(Health(HealthStatus::kFailing));
}

TEST_F(HydrologyParamsTest, ValidSidecarLoadsWithNothingUnboundAndSnapshotsTheDefaults)
{
    ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
    EXPECT_TRUE(stage.Parameters().IsLoaded());
    EXPECT_FALSE(Health(HealthStatus::kFailing));
    EXPECT_NE(0u, stage.ParametersHash());
    EXPECT_EQ(1u, sidecar.reads);
    const HydrologyParameters p = Live();
    EXPECT_FLOAT_EQ(0.25f, p.freezeThreshold);
    EXPECT_FLOAT_EQ(0.6f, p.soilCapacity[T::B("Biome.Grassland")]);
    EXPECT_EQ(3, p.glacierOnsetYears);

    // The same file, loaded again, gives the same hash.
    CoW::Hydrology::HydrologyParameterStore second;
    CountingSource again;
    ParamError e2;
    ASSERT_TRUE(second.Load(again, T::ShippedBiomeRegistry(), e2));
    EXPECT_EQ(stage.ParametersHash(), second.Hash());
}

TEST_F(HydrologyParamsTest, ActivePackIsAppliedAtLoad)
{
    std::vector<Json::Value> packs;
    packs.push_back(ParseJson(std::string(kPackHead) + "\"freeze.rate\":0.7}"));
    stage.SetActivePacks(packs);
    ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
    EXPECT_FLOAT_EQ(0.7f, Live().freezeRate);
}

TEST_F(HydrologyParamsTest, AFaultedPackFailsTheLoadNamingTheFormatField)
{
    std::vector<Json::Value> packs;
    packs.push_back(ParseJson("{\"format\":\"draoi.weather_params\",\"version\":1,\"freeze.rate\":0.7}"));
    stage.SetActivePacks(packs);
    EXPECT_FALSE(Load());
    EXPECT_STREQ("format", err.key);
    EXPECT_TRUE(Health(HealthStatus::kFailing));
}

// ---- AC 48: a queued set is effective at the NEXT Capture, not before; an invalid one queues nothing ---------------------

TEST_F(HydrologyParamsTest, ValidSetIsEffectiveAtTheNextCaptureNotBefore)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    Step(0);
    ASSERT_FLOAT_EQ(0.25f, stage.LastLatchedParameters().freezeThreshold);

    ASSERT_TRUE(stage.QueueParameterSet("freeze.threshold", 0.3f, err));
    EXPECT_EQ(1u, stage.QueueCount());
    EXPECT_FLOAT_EQ(0.25f, Live().freezeThreshold);                            // not before Capture
    EXPECT_FLOAT_EQ(0.25f, stage.LastLatchedParameters().freezeThreshold);

    Step(Day(1));
    EXPECT_FLOAT_EQ(0.3f, Live().freezeThreshold);
    EXPECT_FLOAT_EQ(0.3f, stage.LastLatchedParameters().freezeThreshold);      // that step ran on the new value
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST_F(HydrologyParamsTest, SetDuringAStepInFlightDoesNotChangeThatStep)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    ASSERT_TRUE(stage.QueueParameterSet("freeze.threshold", 0.3f, err));
    stage.Run(exec);
    stage.Commit();
    EXPECT_FLOAT_EQ(0.25f, stage.LastLatchedParameters().freezeThreshold);
    EXPECT_FLOAT_EQ(0.25f, Live().freezeThreshold);
    Step(Day(1));
    EXPECT_FLOAT_EQ(0.3f, stage.LastLatchedParameters().freezeThreshold);
}

TEST_F(HydrologyParamsTest, InvalidSetReturnsFalseNamingTheKeyAndQueuesNothing)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    EXPECT_FALSE(stage.QueueParameterSet("freeze.no_such_key", 0.3f, err));
    EXPECT_STREQ("freeze.no_such_key", err.key);
    EXPECT_NE('\0', err.reason[0]);
    EXPECT_EQ(0u, stage.QueueCount());

    EXPECT_FALSE(stage.QueueParameterSet("freeze.rate", 9.0f, err));   // out of the 0..1 range: strict
    EXPECT_STREQ("freeze.rate", err.key);
    EXPECT_EQ(0u, stage.QueueCount());

    EXPECT_FALSE(stage.QueueParameterSet("hydro.biome.soil_capacity.Biome.NoSuchBiome", 0.5f, err));
    EXPECT_EQ(0u, stage.QueueCount());

    const std::string longKey(200, 'k');
    EXPECT_FALSE(stage.QueueParameterSet(longKey.c_str(), 0.5f, err));
    EXPECT_EQ(0u, stage.QueueCount());
    EXPECT_FALSE(stage.QueueParameterSet(nullptr, 0.5f, err));
    EXPECT_EQ(0u, stage.QueueCount());

    EXPECT_FLOAT_EQ(0.25f, Live().freezeThreshold);   // the live values are untouched by the probe check
    EXPECT_FALSE(Health(HealthStatus::kFailing));
}

TEST_F(HydrologyParamsTest, SetBeforeAnySidecarIsLoadedIsRefused)
{
    EXPECT_FALSE(stage.QueueParameterSet("freeze.rate", 0.3f, err));
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST_F(HydrologyParamsTest, BiomeTableKeyFormSetsOneBiomeColumnEntry)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    Step(0);
    const Draoi::HexWorld::BiomeIndex grass = T::B("Biome.Grassland");
    const Draoi::HexWorld::BiomeIndex forest = T::B("Biome.TemperateForest");
    ASSERT_FLOAT_EQ(0.6f, stage.LastLatchedParameters().soilCapacity[grass]);

    ASSERT_TRUE(stage.QueueParameterSet("hydro.biome.soil_capacity.Biome.Grassland", 0.75f, err)) << err.key << ": " << err.reason;
    EXPECT_FLOAT_EQ(0.6f, Live().soilCapacity[grass]);   // not before Capture
    Step(Day(1));
    EXPECT_FLOAT_EQ(0.75f, stage.LastLatchedParameters().soilCapacity[grass]);
    EXPECT_FLOAT_EQ(0.9f, stage.LastLatchedParameters().soilCapacity[forest]);   // the other entries are untouched
    EXPECT_GT(Live().infilRate[grass], 0.0f);                                    // the other columns still bind
}

// ---- AC 49: ApplyPack lenient and atomic; reload only at Capture; a failing reload keeps the previous values and logs ------

TEST_F(HydrologyParamsTest, ApplyPackClampsAnOutOfRangeValueAndAppliesTheGoodKeys)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    std::vector<std::string> warnings;
    ASSERT_TRUE(stage.ApplyPack(ParseJson(std::string(kPackHead) + "\"freeze.rate\":9.0,\"freeze.thaw_rate\":0.5}"), &warnings, err));
    EXPECT_FLOAT_EQ(1.0f, Live().freezeRate);        // clamped to the range max, lenient
    EXPECT_FLOAT_EQ(0.5f, Live().freezeThawRate);
    EXPECT_GE(warnings.size(), 1u);
    Step(0);
    EXPECT_FLOAT_EQ(0.5f, stage.LastLatchedParameters().freezeThawRate);
}

TEST_F(HydrologyParamsTest, ApplyPackIsAtomicAWrongFormatChangesNothing)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    const uint64_t hash = stage.ParametersHash();
    EXPECT_FALSE(stage.ApplyPack(ParseJson("{\"format\":\"draoi.weather_params\",\"version\":1,\"freeze.rate\":0.7}"), nullptr, err));
    EXPECT_STREQ("format", err.key);
    EXPECT_FLOAT_EQ(0.5f, Live().freezeRate);
    EXPECT_EQ(hash, stage.ParametersHash());
    EXPECT_FALSE(stage.ApplyPack(Json::Value(7), nullptr, err));
    EXPECT_EQ(hash, stage.ParametersHash());
}

TEST_F(HydrologyParamsTest, QueuedPackAppliesAtCaptureAndIsVisibleToThatStep)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    ASSERT_TRUE(stage.QueueParameterPack(ParseJson(std::string(kPackHead) + "\"freeze.rate\":0.7,\"freeze.thaw_rate\":0.4}"), err));
    EXPECT_FLOAT_EQ(0.5f, Live().freezeRate);   // nothing before Capture
    Step(0);
    EXPECT_FLOAT_EQ(0.7f, Live().freezeRate);
    EXPECT_FLOAT_EQ(0.7f, stage.LastLatchedParameters().freezeRate);
    EXPECT_FLOAT_EQ(0.4f, stage.LastLatchedParameters().freezeThawRate);
}

TEST_F(HydrologyParamsTest, QueuePackRefusesANonObject)
{
    ASSERT_TRUE(Load());
    EXPECT_FALSE(stage.QueueParameterPack(Json::Value(3), err));
    EXPECT_STREQ("pack", err.key);
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST_F(HydrologyParamsTest, ReloadReadsTheFileOnlyAtCaptureAndRestoresTheSidecarValues)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    ASSERT_TRUE(stage.QueueParameterSet("freeze.rate", 0.8f, err));
    Step(0);
    ASSERT_FLOAT_EQ(0.8f, Live().freezeRate);
    const uint64_t changedHash = stage.ParametersHash();

    ASSERT_TRUE(stage.QueueReload());
    EXPECT_FLOAT_EQ(0.8f, Live().freezeRate);   // not before Capture
    Step(Day(1));
    EXPECT_FLOAT_EQ(0.5f, Live().freezeRate);
    EXPECT_FLOAT_EQ(0.5f, stage.LastLatchedParameters().freezeRate);
    EXPECT_NE(changedHash, stage.ParametersHash());
}

TEST_F(HydrologyParamsTest, ReloadReappliesTheActivePacks)
{
    std::vector<Json::Value> packs;
    packs.push_back(ParseJson(std::string(kPackHead) + "\"freeze.rate\":0.7}"));
    stage.SetActivePacks(packs);
    ASSERT_TRUE(Load());
    SpinUp(1);
    ASSERT_TRUE(stage.QueueParameterSet("freeze.rate", 0.9f, err));
    Step(0);
    ASSERT_TRUE(stage.QueueReload());
    Step(Day(1));
    EXPECT_FLOAT_EQ(0.7f, Live().freezeRate);
}

TEST_F(HydrologyParamsTest, FailedReloadKeepsThePreviousValuesAndLogsAnError)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    ASSERT_TRUE(stage.QueueParameterSet("freeze.rate", 0.8f, err));
    Step(0);
    const uint64_t hash = stage.ParametersHash();

    sidecar.fail = true;
    ASSERT_TRUE(stage.QueueReload());
    Step(Day(1));
    EXPECT_FLOAT_EQ(0.8f, Live().freezeRate);
    EXPECT_EQ(hash, stage.ParametersHash());
    EXPECT_GE(log.Errors("parameter reload failed"), 1u);
    EXPECT_FALSE(Health(HealthStatus::kFailing));   // a failed reload is not a stage fault
    EXPECT_TRUE(stage.IsReady());

    // A reload that parses but breaks a default keeps the previous values too, and names the key.
    Json::Value doc = Sidecar();
    (*FindEntry(doc, "freeze.thaw_rate"))["default"] = 7.0;
    sidecar.fail = false;
    sidecar.text = DumpJson(doc);
    ASSERT_TRUE(stage.QueueReload());
    Step(Day(2));
    EXPECT_FLOAT_EQ(0.8f, Live().freezeRate);
    EXPECT_GE(log.Errors("freeze.thaw_rate"), 1u);

    // And a good file works again afterwards.
    sidecar.text = SidecarText();
    ASSERT_TRUE(stage.QueueReload());
    Step(Day(3));
    EXPECT_FLOAT_EQ(0.5f, Live().freezeRate);
}

// ---- AC 51: a biome edit takes effect at the next Capture; the step in flight is unchanged ---------------------------------

TEST_F(HydrologyParamsTest, BiomeEditIsEffectiveAtTheNextCaptureNotBefore)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    const uint32_t cell = 5;
    const Draoi::HexWorld::BiomeIndex grass = T::B("Biome.Grassland");
    const Draoi::HexWorld::BiomeIndex desert = T::B("Biome.Desert");
    Step(0);
    ASSERT_EQ(grass, stage.CommittedSim()->Terrain().biome[cell]);

    ASSERT_TRUE(stage.QueueBiomeChange(cell, desert));
    EXPECT_EQ(grass, stage.CommittedSim()->Terrain().biome[cell]);   // not before Capture
    Step(Day(1));
    EXPECT_EQ(desert, stage.CommittedSim()->Terrain().biome[cell]);
}

TEST_F(HydrologyParamsTest, BiomeEditQueuedDuringAStepLeavesThatStepUnchanged)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    const uint32_t cell = 5;
    const Draoi::HexWorld::BiomeIndex grass = T::B("Biome.Grassland");
    const Draoi::HexWorld::BiomeIndex desert = T::B("Biome.Desert");
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    ASSERT_TRUE(stage.QueueBiomeChange(cell, desert));
    stage.Run(exec);
    stage.Commit();
    EXPECT_EQ(grass, stage.CommittedSim()->Terrain().biome[cell]);   // the step in flight ran on the old biome
    Step(Day(1));
    EXPECT_EQ(desert, stage.CommittedSim()->Terrain().biome[cell]);
}

TEST_F(HydrologyParamsTest, BiomeEditSurvivesARetriedCaptureAndAppliesOnce)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    const uint32_t cell = 5;
    const Draoi::HexWorld::BiomeIndex desert = T::B("Biome.Desert");
    ASSERT_TRUE(stage.QueueBiomeChange(cell, desert));
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(Day(3)));   // captured, then retried before Run
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(Day(2)));
    stage.Run(exec);
    stage.Commit();
    EXPECT_EQ(desert, stage.CommittedSim()->Terrain().biome[cell]);
    Step(Day(4));   // the committed edit is not re-applied: a later edit of the same cell wins
    ASSERT_TRUE(stage.QueueBiomeChange(cell, T::B("Biome.Tundra")));
    Step(Day(5));
    EXPECT_EQ(T::B("Biome.Tundra"), stage.CommittedSim()->Terrain().biome[cell]);
}

// ---- AC 52: no sidecar read after init except through a queued reload -------------------------------------------------------

TEST_F(HydrologyParamsTest, NoSidecarReadAfterInitExceptThroughAQueuedReload)
{
    ASSERT_TRUE(Load());
    ASSERT_EQ(1u, sidecar.reads);
    SpinUp(1);
    ASSERT_TRUE(stage.QueueParameterSet("freeze.threshold", 0.3f, err));
    ASSERT_TRUE(stage.QueueParameterPack(ParseJson(std::string(kPackHead) + "\"freeze.rate\":0.7}"), err));
    ASSERT_TRUE(stage.QueueBiomeChange(5, T::B("Biome.Desert")));
    ASSERT_TRUE(stage.ApplyPack(ParseJson(std::string(kPackHead) + "\"freeze.thaw_rate\":0.4}"), nullptr, err));
    for (uint32_t i = 0; i < 4; ++i) { Step(Day(i)); }
    stage.OnWorldComplete(2);
    stage.Update();
    Step(Day(4));
    EXPECT_EQ(1u, sidecar.reads);

    ASSERT_TRUE(stage.QueueReload());
    EXPECT_EQ(1u, sidecar.reads);   // queued only: the read happens at Capture
    Step(Day(5));
    EXPECT_EQ(2u, sidecar.reads);
    Step(Day(6));
    EXPECT_EQ(2u, sidecar.reads);
}
}

// ---- Task 14 (D1; ACs 66, 68): init-only keys -------------------------------------------------------------------------------
// Refused by a live set; accepted by packs and reloads (stored, effective at the next Initialise, one deferred-key Warning).

namespace
{
// Every sidecar key (schema order) the rules classify as init-only.
std::vector<std::string> SchemaInitOnlyKeys(Dia::Attribute::ParameterFile& file)
{
    std::vector<std::string> keys;
    const Dia::Attribute::AttributeSchema& schema = file.Schema();
    for (unsigned i = 0; i < schema.GetAttributeCount(); ++i)
    {
        const std::string key = schema.GetAttributeByIndex(i).fullKey.AsCStr();
        if (CoW::Hydrology::ParameterRules::IsInitOnlyKey(key.c_str())) { keys.push_back(key); }
    }
    return keys;
}
}

TEST_F(HydrologyParamsTest, InitOnlyRulesMatchTheSidecarsInitOnlySet)
{
    ASSERT_TRUE(Load());
    Dia::Attribute::ParameterFile* file = stage.ParameterFile();
    ASSERT_NE(nullptr, file);
    const std::vector<std::string> classified = SchemaInitOnlyKeys(*file);

    // Every exact key in the list exists in the sidecar/binding.
    uint32_t n = 0;
    const char* const* exact = CoW::Hydrology::ParameterRules::InitOnlyKeys(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        EXPECT_NE(nullptr, file->Schema().FindAttribute(StringCRC(exact[i]))) << exact[i] << " is in the rules but not in the sidecar";
        EXPECT_TRUE(CoW::Hydrology::ParameterRules::IsInitOnlyKey(exact[i]));
    }
    // Every prefix matches at least one sidecar key.
    const char* const* prefixes = CoW::Hydrology::ParameterRules::InitOnlyPrefixes(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        bool any = false;
        for (const std::string& k : classified) { any = any || k.compare(0, std::strlen(prefixes[i]), prefixes[i]) == 0; }
        EXPECT_TRUE(any) << prefixes[i] << " matches no sidecar key";
    }
    // The classified set is exactly the expected hand-written one (so a new sidecar key under a rule is noticed here).
    const std::vector<std::string> expected = { "basin.depth_scale", "basin.min_cells", "basin.min_capacity", "init.soil_fraction",
                                                "init.ground_fraction", "init.river_baseline", "spinup.lake_seed_cold",
                                                "spinup.glacier_seed_max" };
    EXPECT_EQ(expected, classified);
    // Live keys are not classified.
    EXPECT_FALSE(CoW::Hydrology::ParameterRules::IsInitOnlyKey("freeze.rate"));
    EXPECT_FALSE(CoW::Hydrology::ParameterRules::IsInitOnlyKey("basin.evap_rate"));
    EXPECT_FALSE(CoW::Hydrology::ParameterRules::IsInitOnlyKey("hydro.biome.soil_capacity.Biome.Grassland"));
    EXPECT_FALSE(CoW::Hydrology::ParameterRules::IsInitOnlyKey(nullptr));
}

TEST_F(HydrologyParamsTest, EveryInitOnlyKeyIsRefusedWithOneWarningAndNothingQueued)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    Dia::Attribute::ParameterFile* file = stage.ParameterFile();
    ASSERT_NE(nullptr, file);
    const std::vector<std::string> keys = SchemaInitOnlyKeys(*file);
    ASSERT_EQ(8u, keys.size());
    for (const std::string& key : keys)
    {
        log.Clear();
        const float current = file->Values().GetValue(StringCRC(key.c_str()));
        EXPECT_FALSE(stage.QueueParameterSet(key.c_str(), current, err)) << key;
        EXPECT_STREQ(key.c_str(), err.key);
        EXPECT_NE('\0', err.reason[0]);
        EXPECT_EQ(0u, stage.QueueCount()) << key;
        EXPECT_EQ(1u, log.Warnings(key.c_str())) << key;
        EXPECT_EQ(1u, log.Warnings("next world")) << key;
        EXPECT_EQ(1u, log.Warnings()) << key;
    }
    EXPECT_FALSE(Health(HealthStatus::kFailing));
}

TEST_F(HydrologyParamsTest, InitOnlyRefusalComesBeforeTheValueCheckAndLeavesLiveSetsWorking)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    Step(0);
    log.Clear();
    EXPECT_FALSE(stage.QueueParameterSet("basin.min_cells", 9999999.0f, err));   // out of range, still the init-only refusal
    EXPECT_EQ(1u, log.Warnings("basin.min_cells"));
    EXPECT_EQ(0u, stage.QueueCount());

    log.Clear();
    ASSERT_TRUE(stage.QueueParameterSet("freeze.threshold", 0.3f, err));           // a live key next to it still works
    EXPECT_EQ(1u, stage.QueueCount());
    EXPECT_EQ(0u, log.Warnings());
    Step(Day(1));
    EXPECT_FLOAT_EQ(0.3f, stage.LastLatchedParameters().freezeThreshold);
}

TEST_F(HydrologyParamsTest, PackWithLiveAndInitOnlyKeysAppliesLiveStoresInitOnlyAndWarnsOnceListingTheDeferred)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    Step(0);
    const float soilBefore = Live().initSoilFraction;
    log.Clear();
    std::vector<std::string> warnings;
    ASSERT_TRUE(stage.ApplyPack(ParseJson(std::string(kPackHead) +
        "\"freeze.rate\":0.7,\"init.soil_fraction\":0.9,\"spinup.glacier_seed_max\":2.5,\"init.ground_fraction\":0.3}"), &warnings, err));
    EXPECT_FLOAT_EQ(0.7f, Live().freezeRate);
    EXPECT_FLOAT_EQ(0.9f, Live().initSoilFraction);       // stored
    EXPECT_NE(soilBefore, Live().initSoilFraction);
    EXPECT_FLOAT_EQ(2.5f, Live().spinupGlacierSeedMax);

    EXPECT_EQ(1u, log.Warnings("init-only"));
    EXPECT_EQ(1u, log.Warnings("init.soil_fraction"));
    EXPECT_EQ(1u, log.Warnings("spinup.glacier_seed_max"));
    EXPECT_EQ(0u, log.Warnings("init.ground_fraction"));   // carried but unchanged: not deferred
    EXPECT_EQ(0u, log.Warnings("freeze.rate"));            // live keys are not listed

    Step(Day(1));
    EXPECT_FLOAT_EQ(0.7f, stage.LastLatchedParameters().freezeRate);   // live: next step
    EXPECT_EQ(1u, log.Warnings("init-only"));                          // nothing more
}

TEST_F(HydrologyParamsTest, QueuedPackWarnsOnceAtCaptureListingTheDeferredKeys)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    Step(0);
    log.Clear();
    ASSERT_TRUE(stage.QueueParameterPack(ParseJson(std::string(kPackHead) + "\"freeze.rate\":0.7,\"basin.min_cells\":5}"), err));
    EXPECT_EQ(0u, log.Warnings("init-only"));   // nothing before Capture
    Step(Day(1));
    EXPECT_EQ(1u, log.Warnings("init-only"));
    EXPECT_EQ(1u, log.Warnings("basin.min_cells"));
    EXPECT_EQ(5, Live().basinMinCells);
    EXPECT_FLOAT_EQ(0.7f, stage.LastLatchedParameters().freezeRate);
}

TEST_F(HydrologyParamsTest, PackWithOnlyLiveKeysWarnsNothingDeferred)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    log.Clear();
    ASSERT_TRUE(stage.ApplyPack(ParseJson(std::string(kPackHead) + "\"freeze.rate\":0.7}"), nullptr, err));
    EXPECT_EQ(0u, log.Warnings("init-only"));
}

TEST_F(HydrologyParamsTest, ReloadWithLiveAndInitOnlyChangesAppliesLiveStoresInitOnlyAndWarnsOnce)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    Step(0);
    Json::Value doc = Sidecar();
    (*FindEntry(doc, "freeze.rate"))["default"] = 0.6;
    (*FindEntry(doc, "init.soil_fraction"))["default"] = 0.8;
    (*FindEntry(doc, "basin.min_capacity"))["default"] = 0.25;
    sidecar.text = DumpJson(doc);
    log.Clear();
    ASSERT_TRUE(stage.QueueReload());
    EXPECT_EQ(0u, log.Warnings("init-only"));
    Step(Day(1));
    EXPECT_FLOAT_EQ(0.6f, stage.LastLatchedParameters().freezeRate);
    EXPECT_FLOAT_EQ(0.8f, Live().initSoilFraction);
    EXPECT_FLOAT_EQ(0.25f, Live().basinMinCapacity);
    EXPECT_EQ(1u, log.Warnings("init-only"));
    EXPECT_EQ(1u, log.Warnings("init.soil_fraction"));
    EXPECT_EQ(1u, log.Warnings("basin.min_capacity"));
    EXPECT_EQ(0u, log.Warnings("basin.min_cells"));
    EXPECT_EQ(0u, log.Warnings("freeze.rate"));
}

TEST_F(HydrologyParamsTest, ReloadWithNoInitOnlyChangeWarnsNothing)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    Step(0);
    log.Clear();
    ASSERT_TRUE(stage.QueueReload());
    Step(Day(1));
    EXPECT_EQ(0u, log.Warnings("init-only"));
}

TEST_F(HydrologyParamsTest, PackBeforeTheWorldInitialisesHasNoDeferredKeysAndNoWarning)
{
    ASSERT_TRUE(Load());
    log.Clear();
    ASSERT_TRUE(stage.ApplyPack(ParseJson(std::string(kPackHead) + "\"init.soil_fraction\":0.9}"), nullptr, err));
    EXPECT_FLOAT_EQ(0.9f, Live().initSoilFraction);
    EXPECT_EQ(0u, log.Warnings("init-only"));

    // The next world uses it: no sim yet, so nothing is deferred and the spin-up input carries the value.
    SpinUp(1);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_FLOAT_EQ(0.9f, stage.LastInitialiseParameters().initSoilFraction);
    EXPECT_EQ(0u, log.Warnings("init-only"));
}

TEST_F(HydrologyParamsTest, TheNextWorldIngestUsesTheStoredInitOnlyValueWhileTheRunningSimKeepsItsOwn)
{
    ASSERT_TRUE(Load());
    SpinUp(1);
    Step(0);
    const float original = stage.LastInitialiseParameters().initSoilFraction;
    ASSERT_FLOAT_EQ(0.5f, original);
    ASSERT_TRUE(stage.ApplyPack(ParseJson(std::string(kPackHead) + "\"init.soil_fraction\":0.9}"), nullptr, err));
    Step(Day(1));
    EXPECT_FLOAT_EQ(original, stage.LastInitialiseParameters().initSoilFraction);   // the running sim is unchanged

    SpinUp(2);   // the next world: ingest snapshots the live store
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_FLOAT_EQ(0.9f, stage.LastInitialiseParameters().initSoilFraction);
}
