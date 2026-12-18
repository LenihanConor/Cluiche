// Hydrology F3 Task 23: HydrologyModule data I/O (AC 59, and AC 68 through the reload path). The dev-only FileWatcher over the
// sidecar and the file packs only queues a reload; nothing is read until the next Capture (a counting sidecar source proves
// it). Driven headless through the module's test seam, as TestHydrologyModule.cpp does.
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaMessageBus/Bus.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/WorldGen/WorldGenerationMessages.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
uint64_t Day(uint32_t week) { return static_cast<uint64_t>(week) * CoW::kDaysPerWeek; }

using Dia::ApplicationFlow::StartResult;
using Dia::Core::StringCRC;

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

// The sidecar text with these `default` values changed.
std::string SidecarWith(std::initializer_list<std::pair<const char*, double>> edits)
{
    Json::Value doc = ParseJson(SidecarText());
    for (const auto& edit : edits)
    {
        bool found = false;
        for (Json::Value& e : doc["entries"])
        {
            if (e["key"].asString() == edit.first) { e["default"] = edit.second; found = true; }
        }
        EXPECT_TRUE(found) << edit.first;
    }
    return DumpJson(doc);
}

std::filesystem::path WriteTemp(const char* name, const std::string& text)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path() / name;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    return path;
}

void Touch(const std::filesystem::path& path, int hoursAhead)
{
    std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() + std::chrono::hours(hoursAhead));
}

std::string JsonEscape(const std::string& s)
{
    std::string out;
    for (char c : s) { if (c == '\\' || c == '"') { out += '\\'; } out += c; }
    return out;
}

// Serves the sidecar text and counts every read.
class CountingSource : public CoW::Hydrology::IHydrologySidecarSource
{
public:
    bool Read(std::string& out, std::string& error) override
    {
        ++reads;
        if (fail) { error = "cannot read hydro_parameters.schema.json (test)"; return false; }
        out = text;
        return true;
    }
    std::string text = SidecarText();
    bool fail = false;
    uint32_t reads = 0;
};

class DataIOProbe : public CoW::HydrologyModule
{
public:
    explicit DataIOProbe(const StringCRC& id) : CoW::HydrologyModule(id) {}
    StartResult CallStart() { return DoStart(); }
    void CallConfigure(const char* json) { OnConfigure(json); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallUpdate()
    {
        Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
        DoUpdate(ctx);
    }
};

// A started module over the test hosts with a counting sidecar source and (optionally) file packs. `watchFile` stands in for the
// watched sidecar path (the counting source serves the text).
struct DataIORig
{
    DataIORig()
        : harness(WsTest::Config("weather,hydro", 7, true))
        , module(StringCRC("HydrologyModule"))
        , fixed(kN)
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::HydrologyUpdated, 4>();
        CoW::HydrologyModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &source;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.SetBiomeRegistry(&T::ShippedBiomeRegistry());
        module.SetSidecarSource(&counting);
        module.GetStage().SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kSynchronous);
        fixed.SetConstant(0.2f, 0.5f);
        module.SetFixedInput(fixed);
    }
    ~DataIORig()
    {
        module.CallStop();
        std::error_code ec;
        std::filesystem::remove(sidecarFile, ec);
        std::filesystem::remove(packFile, ec);
    }

    // Writes the watched stand-in files and starts the module with the given config extras.
    void Start(const char* tag, bool withPack, const std::string& packText, const char* devReload = "true")
    {
        sidecarFile = WriteTemp((std::string("hydro_dataio_sidecar_") + tag + ".json").c_str(), "{}");
        std::string config = "{\"parameters\":\"" + JsonEscape(sidecarFile.string()) + "\"";
        if (withPack)
        {
            packFile = WriteTemp((std::string("hydro_dataio_pack_") + tag + ".json").c_str(), packText);
            config += ",\"packs\":[\"" + JsonEscape(packFile.string()) + "\"]";
        }
        if (devReload != nullptr) { config += std::string(",\"dev_reload\":") + devReload; }
        config += "}";
        module.CallConfigure(config.c_str());
        ASSERT_TRUE(module.ConfigOk()) << module.ConfigErrorKey() << ": " << module.ConfigErrorReason();
        ASSERT_EQ(StartResult::kReady, module.CallStart());
    }
    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
    }
    void Step(uint64_t day)
    {
        auto& stage = module.GetStage();
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
        bus.Update();
    }
    HydrologyParameters Live() const
    {
        HydrologyParameters p;
        module.GetStage().Parameters().Snapshot(p);
        return p;
    }

    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    WsTest::Harness harness;
    DataIOProbe module;
    Dia::MessageBus::Bus bus;
    FakeWorldSource source;
    FakeHold hold;
    FixedWaterInput fixed;
    CountingSource counting;
    Dia::ParallelExecutor::SerialExecutor exec;
    std::filesystem::path sidecarFile, packFile;
};

std::string PackText(const char* body) { return std::string(kPackHead) + body + "}"; }
}

// ---- AC 59: a watched change queues one reload; nothing is read until the next Capture -----------------------------------------

TEST(HydrologyDataIOSidecar, FileChangeQueuesExactlyOneReloadAndNothingIsReadUntilTheNextCapture)
{
    DataIORig rig;
    rig.Start("a", false, "");
    EXPECT_EQ(1u, rig.module.DataWatchCount());
    rig.Announce(1);
    rig.Step(0);
    auto& stage = rig.module.GetStage();
    ASSERT_EQ(1u, rig.counting.reads);   // the load

    rig.module.CallUpdate();   // no change yet
    EXPECT_EQ(0u, stage.QueueCount());

    rig.counting.text = SidecarWith({ { "freeze.rate", 0.6 } });
    Touch(rig.sidecarFile, 1);
    const uint64_t hashBefore = stage.ParametersHash();
    rig.module.CallUpdate();
    EXPECT_EQ(1u, stage.QueueCount());
    rig.module.CallUpdate();   // same mtime: no second event
    EXPECT_EQ(1u, stage.QueueCount());
    EXPECT_EQ(1u, rig.counting.reads);                 // not read at the file event
    EXPECT_EQ(hashBefore, stage.ParametersHash());     // not applied at the file event

    rig.Step(Day(1));
    EXPECT_EQ(2u, rig.counting.reads);                 // read at Capture
    EXPECT_EQ(0u, stage.QueueCount());
    EXPECT_NE(hashBefore, stage.ParametersHash());
    EXPECT_FLOAT_EQ(0.6f, stage.LastLatchedParameters().freezeRate);
}

TEST(HydrologyDataIOSidecar, StopUnwatchesTheFiles)
{
    DataIORig rig;
    rig.Start("b", true, PackText("\"freeze.rate\":0.7"));
    EXPECT_EQ(2u, rig.module.DataWatchCount());   // the sidecar plus the pack file
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.module.DataWatchCount());
}

TEST(HydrologyDataIOPack, PackFileChangeQueuesOneReloadAndTheFileIsReadAtCaptureNotAtTheEvent)
{
    DataIORig rig;
    rig.Start("c", true, PackText("\"freeze.rate\":0.7"));
    rig.Announce(1);
    rig.Step(0);
    auto& stage = rig.module.GetStage();
    EXPECT_FLOAT_EQ(0.7f, stage.LastLatchedParameters().freezeRate);
    const uint32_t readsBefore = rig.counting.reads;

    WriteTemp("hydro_dataio_pack_c.json", PackText("\"freeze.rate\":0.8"));
    Touch(rig.packFile, 1);
    rig.module.CallUpdate();
    EXPECT_EQ(1u, stage.QueueCount());
    EXPECT_EQ(readsBefore, rig.counting.reads);
    // A further edit between the event and Capture is what Capture sees: the pack file is read at Capture.
    WriteTemp("hydro_dataio_pack_c.json", PackText("\"freeze.rate\":0.9"));
    EXPECT_FLOAT_EQ(0.7f, rig.Live().freezeRate);   // still the old pack

    rig.Step(Day(1));
    EXPECT_EQ(readsBefore + 1u, rig.counting.reads);
    EXPECT_FLOAT_EQ(0.9f, stage.LastLatchedParameters().freezeRate);
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST(HydrologyDataIOPack, SidecarAndPackChangedTogetherQueueOneReload)
{
    DataIORig rig;
    rig.Start("d", true, PackText("\"freeze.rate\":0.7"));
    rig.Announce(1);
    rig.Step(0);
    Touch(rig.sidecarFile, 1);
    Touch(rig.packFile, 1);
    rig.module.CallUpdate();
    EXPECT_EQ(1u, rig.module.GetStage().QueueCount());
}

// ---- No watcher in a shipping config -----------------------------------------------------------------------------------------

TEST(HydrologyDataIOShipping, DevReloadFalseOrUnsetInTestHostsMeansNoWatcherAndNoReload)
{
    for (const char* devReload : { "false", static_cast<const char*>(nullptr) })
    {
        DataIORig rig;
        rig.Start("e", true, PackText("\"freeze.rate\":0.7"), devReload);
        EXPECT_EQ(0u, rig.module.DataWatchCount());
        rig.Announce(1);
        rig.Step(0);
        Touch(rig.sidecarFile, 1);
        Touch(rig.packFile, 1);
        rig.module.CallUpdate();
        EXPECT_EQ(0u, rig.module.GetStage().QueueCount());
    }
}

TEST(HydrologyDataIOShipping, DevReloadMustBeABoolean)
{
    DataIOProbe module(StringCRC("HydrologyModule"));
    module.CallConfigure("{\"dev_reload\":\"yes\"}");
    EXPECT_FALSE(module.ConfigOk());
    EXPECT_EQ("dev_reload", module.ConfigErrorKey());
}

// ---- A bad edit keeps the previous values and logs ---------------------------------------------------------------------------

TEST(HydrologyDataIOBadEdit, UnparseableSidecarKeepsPreviousValuesAndLogsOneError)
{
    DataIORig rig;
    rig.Start("f", false, "");
    rig.Announce(1);
    rig.Step(0);
    auto& stage = rig.module.GetStage();
    const uint64_t hashBefore = stage.ParametersHash();
    const float rateBefore = stage.LastLatchedParameters().freezeRate;

    rig.counting.text = "{ this is not json";
    Touch(rig.sidecarFile, 1);
    rig.module.CallUpdate();
    rig.log.Clear();
    rig.Step(Day(1));
    EXPECT_EQ(1u, rig.log.Errors("previous values kept"));
    EXPECT_EQ(hashBefore, stage.ParametersHash());
    EXPECT_FLOAT_EQ(rateBefore, stage.LastLatchedParameters().freezeRate);
}

TEST(HydrologyDataIOBadEdit, UnreadableSidecarKeepsPreviousValuesAndLogsOneError)
{
    DataIORig rig;
    rig.Start("g", false, "");
    rig.Announce(1);
    rig.Step(0);
    auto& stage = rig.module.GetStage();
    const uint64_t hashBefore = stage.ParametersHash();

    rig.counting.fail = true;
    Touch(rig.sidecarFile, 1);
    rig.module.CallUpdate();
    rig.log.Clear();
    rig.Step(Day(1));
    EXPECT_EQ(1u, rig.log.Errors("previous values kept"));
    EXPECT_EQ(hashBefore, stage.ParametersHash());
}

TEST(HydrologyDataIOBadEdit, BadPackFileKeepsThePreviousPacksAndLogsAndTheSidecarStillReloads)
{
    DataIORig rig;
    rig.Start("h", true, PackText("\"freeze.rate\":0.7"));
    rig.Announce(1);
    rig.Step(0);
    auto& stage = rig.module.GetStage();
    ASSERT_FLOAT_EQ(0.7f, stage.LastLatchedParameters().freezeRate);

    WriteTemp("hydro_dataio_pack_h.json", "{ not json");
    Touch(rig.packFile, 1);
    rig.module.CallUpdate();
    rig.log.Clear();
    rig.Step(Day(1));
    EXPECT_EQ(1u, rig.log.Errors("previous packs kept"));
    EXPECT_FLOAT_EQ(0.7f, stage.LastLatchedParameters().freezeRate);   // the old pack is still applied
    EXPECT_EQ(0u, rig.log.Errors("previous values kept"));              // the reload itself went through
}

// ---- AC 68 via the reload path ----------------------------------------------------------------------------------------------

TEST(HydrologyDataIOInitOnly, ReloadedSidecarStoresInitOnlyAppliesLiveAtTheNextStepAndWarnsOnce)
{
    DataIORig rig;
    rig.Start("i", false, "");
    rig.Announce(1);
    rig.Step(0);
    auto& stage = rig.module.GetStage();
    const float initBefore = stage.LastInitialiseParameters().initSoilFraction;

    rig.counting.text = SidecarWith({ { "freeze.rate", 0.6 }, { "init.soil_fraction", 0.8 }, { "basin.min_capacity", 0.25 } });
    Touch(rig.sidecarFile, 1);
    rig.module.CallUpdate();
    rig.log.Clear();
    EXPECT_EQ(0u, rig.log.Warnings("init-only"));   // nothing before Capture
    rig.Step(Day(1));
    EXPECT_FLOAT_EQ(0.6f, stage.LastLatchedParameters().freezeRate);   // live: this step
    EXPECT_FLOAT_EQ(0.8f, rig.Live().initSoilFraction);                // init-only: stored
    EXPECT_FLOAT_EQ(0.25f, rig.Live().basinMinCapacity);
    EXPECT_FLOAT_EQ(initBefore, stage.LastInitialiseParameters().initSoilFraction);   // the running sim keeps its own
    EXPECT_EQ(1u, rig.log.Warnings("init-only"));
    EXPECT_EQ(1u, rig.log.Warnings("init.soil_fraction"));
    EXPECT_EQ(1u, rig.log.Warnings("basin.min_capacity"));
    EXPECT_EQ(0u, rig.log.Warnings("freeze.rate"));
    rig.Step(Day(2));
    EXPECT_EQ(1u, rig.log.Warnings("init-only"));   // nothing more
}

TEST(HydrologyDataIOInitOnly, ReloadedPackFileWithLiveAndInitOnlyKeysAppliesLiveStoresInitOnlyAndWarnsOnce)
{
    DataIORig rig;
    rig.Start("j", true, PackText("\"freeze.rate\":0.7"));
    rig.Announce(1);
    rig.Step(0);
    auto& stage = rig.module.GetStage();
    const float initBefore = stage.LastInitialiseParameters().initSoilFraction;

    WriteTemp("hydro_dataio_pack_j.json", PackText("\"freeze.rate\":0.65,\"init.soil_fraction\":0.9"));
    Touch(rig.packFile, 1);
    rig.module.CallUpdate();
    rig.log.Clear();
    EXPECT_EQ(0u, rig.log.Warnings("init-only"));
    rig.Step(Day(1));
    EXPECT_FLOAT_EQ(0.65f, stage.LastLatchedParameters().freezeRate);
    EXPECT_FLOAT_EQ(0.9f, rig.Live().initSoilFraction);
    EXPECT_FLOAT_EQ(initBefore, stage.LastInitialiseParameters().initSoilFraction);
    EXPECT_EQ(1u, rig.log.Warnings("init-only"));
    EXPECT_EQ(1u, rig.log.Warnings("init.soil_fraction"));
    EXPECT_EQ(0u, rig.log.Warnings("freeze.rate"));
}
