// CoW::HydrologyPackParticipant (kind "hydro"): the asset-bundle participant over HydrologyModule's parameter store.
// Hydrology F3 Task 24 (ACs 60, 61, 68 pack path). Apply takes a hydro parameter pack (HydrologyStage::ApplyPack semantics);
// Capture returns the diff pack.
// Suites: HydrologyPackParticipant (contract + rules), HydrologyParticipantRegistration (module is a provider; absent module is
// skipped; the shipped cow_main.diaapp entry).
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Hydrology/HydrologyPackParticipant.h>
#include <World/AssetBundle/BundleModuleConfig.h>
#include <World/AssetBundle/ParticipantWiring.h>
#include <World/AssetBundle/ParticipantProviders.h>
#include <World/AssetBundle/IWorldAssetParticipantProvider.h>
#include <DraoiHexWorldAssetBundle/Testing/ParticipantContractTests.h>
#include "HydrologyStageTestFixture.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace
{
using Dia::Core::StringCRC;
using Draoi::HexWorld::AssetBundle::ApplyReport;
using Draoi::HexWorld::AssetBundle::IWorldAssetParticipant;
namespace Contract = Draoi::HexWorld::AssetBundle::Testing;

constexpr const char* kFormat = "draoi.hydro_params";
constexpr const char* kShippedSidecar = "Cluiche/Assets/CoW/Global/Hydrology/hydro_parameters.schema.json";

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

std::string ReadRepoText(const char* relative)
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / relative;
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
    return std::string();
}

const std::string& SidecarText() { static const std::string text = ReadShippedSidecar(); return text; }

class CountingSource : public CoW::Hydrology::IHydrologySidecarSource
{
public:
    bool Read(std::string& out, std::string&) override
    {
        ++reads;
        out = SidecarText();
        return true;
    }
    uint32_t reads = 0;
};

// A hydrology module (never started through DoStart: the pack path only needs its stage) whose stage runs on a hand-built world
// and the shipped sidecar loaded through a counting source.
struct PackRig
{
    explicit PackRig(bool load = true) : module(StringCRC("HydrologyModule"))
    {
        auto& stage = module.GetStage();
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        stage.SetSidecarSource(&sidecar);
        stage.Start();
        if (load) { loaded = stage.LoadParameters(err); }
    }
    ~PackRig() { module.GetStage().Stop(); }

    void SpinUp(uint32_t revision)
    {
        module.GetStage().OnWorldComplete(revision);
        module.GetStage().Update();
    }
    void Step(uint64_t day)
    {
        auto& stage = module.GetStage();
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    HydrologyParameters Live()
    {
        HydrologyParameters p;
        module.GetStage().Parameters().Snapshot(p);
        return p;
    }

    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    FakeWorldSource source;
    FakeHold hold;
    FakeView view;
    CountingSource sidecar;
    CoW::HydrologyModule module;
    CoW::Hydrology::ParamError err;
    Dia::ParallelExecutor::SerialExecutor exec;
    bool loaded = false;
};

Json::Value Pack(double freezeRate)
{
    Json::Value v(Json::objectValue);
    v["format"] = kFormat;
    v["version"] = 1;
    v["freeze.rate"] = freezeRate;
    return v;
}

Json::Value EnvelopeOnly()
{
    Json::Value v(Json::objectValue);
    v["format"] = kFormat;
    v["version"] = 1;
    return v;
}

bool IsEnvelopeKey(const std::string& k) { return k == "format" || k == "version" || k == "basedOn"; }

// Diff against diff: the same non-envelope keys with floats equal to 1e-6.
bool DiffEquals(const Json::Value& a, const Json::Value& b)
{
    if (!a.isObject() || !b.isObject()) { return false; }
    if (a["format"] != b["format"] && !(a["format"].isNull() || b["format"].isNull())) { return false; }
    for (const Json::Value* x : { &a, &b })
    {
        const Json::Value* y = (x == &a) ? &b : &a;
        for (const std::string& k : x->getMemberNames())
        {
            if (IsEnvelopeKey(k)) { continue; }
            if (!y->isMember(k)) { return false; }
            if (std::fabs((*x)[k].asDouble() - (*y)[k].asDouble()) > 1e-6) { return false; }
        }
    }
    return true;
}

class OwnedHydroParticipant : public IWorldAssetParticipant
{
public:
    PackRig rig;
    CoW::HydrologyPackParticipant inner{ rig.module };
    StringCRC Kind() const override { return inner.Kind(); }
    StringCRC PackFormat() const override { return inner.PackFormat(); }
    bool Apply(const Json::Value& v, ApplyReport& r) override { return inner.Apply(v, r); }
    Json::Value Capture() const override { return inner.Capture(); }
    bool IsReady(uint32_t rev) const override { return inner.IsReady(rev); }
};

Contract::ParticipantContractFactory MakeHydroFactory()
{
    Contract::ParticipantContractFactory f;
    f.mName = "hydro";
    f.mCreate = [] { return std::unique_ptr<IWorldAssetParticipant>(new OwnedHydroParticipant()); };
    f.mDefaultsEquivalent = EnvelopeOnly();
    f.mValue = Pack(0.7);
    f.mSecondValue = Pack(0.3);
    Json::Value bad = Pack(0.6);
    bad["format"] = "cow.not_hydro";
    f.mBadValue = bad;
    f.mRevision = 1;
    f.mInitialise = [](IWorldAssetParticipant& p, uint32_t rev) { static_cast<OwnedHydroParticipant&>(p).rig.SpinUp(rev); };
    f.mEquals = &DiffEquals;
    return f;
}
}

// AC 60: the shared participant contract.
DRAOI_PARTICIPANT_CONTRACT_TESTS(HydrologyPackParticipantContract)
INSTANTIATE_TEST_SUITE_P(HydrologyPackParticipant, HydrologyPackParticipantContract,
    ::testing::Values(MakeHydroFactory()), ParticipantContractNameGenerator);

TEST(HydrologyPackParticipant, KindIsHydroAndPackFormatMatchesTheSidecar)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded) << rig.err.key << ": " << rig.err.reason;
    CoW::HydrologyPackParticipant p(rig.module);
    EXPECT_EQ(p.Kind(), StringCRC("hydro"));
    EXPECT_EQ(p.PackFormat(), StringCRC(kFormat));
    EXPECT_EQ(p.PackFormat(), StringCRC(p.Capture()["format"].asString().c_str()));
}

TEST(HydrologyPackParticipant, CaptureOfUntouchedParametersIsEnvelopeOnly)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    CoW::HydrologyPackParticipant p(rig.module);
    const Json::Value c = p.Capture();
    ASSERT_TRUE(c.isObject());
    for (const std::string& k : c.getMemberNames()) { EXPECT_TRUE(IsEnvelopeKey(k)) << k; }
    EXPECT_TRUE(c.isMember("basedOn"));
}

TEST(HydrologyPackParticipant, ApplyShowsInCaptureAtOnceAndInTheNextStepsParameters)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    rig.SpinUp(1);
    CoW::HydrologyPackParticipant p(rig.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(Pack(0.7), r)) << r.mError;
    EXPECT_EQ(r.mWarnings.size(), 1u);   // the hand-written pack has no basedOn: the one staleness warning, nothing else
    if (!r.mWarnings.empty()) { EXPECT_EQ(r.mWarnings[0].find("basedOn"), 0u) << r.mWarnings[0]; }
    EXPECT_NEAR(p.Capture()["freeze.rate"].asDouble(), 0.7, 1e-6);
    EXPECT_NEAR(rig.Live().freezeRate, 0.7f, 1e-6f);
    rig.Step(0);
    EXPECT_NEAR(rig.module.GetStage().LastLatchedParameters().freezeRate, 0.7f, 1e-6f);   // lands at the next step's latch
    EXPECT_EQ(rig.sidecar.reads, 1u);                                                    // the sidecar is not read again
}

// AC 60: lenient (a bad key among good ones does not sink the pack) and atomic.
TEST(HydrologyPackParticipant, UnknownKeyAmongGoodKeysIsDroppedWithAWarningAndTheRestApplies)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    CoW::HydrologyPackParticipant p(rig.module);
    Json::Value pack = Pack(0.7);
    pack["freeze.thaw_rate"] = 0.4;
    pack["freeze.no_such_key"] = 1.0;
    ApplyReport r;
    ASSERT_TRUE(p.Apply(pack, r)) << r.mError;
    ASSERT_EQ(r.mWarnings.size(), 2u);   // the missing basedOn, then the unknown key
    unsigned unknown = 0;
    for (const std::string& w : r.mWarnings) { if (w.find("freeze.no_such_key") != std::string::npos) { ++unknown; } }
    EXPECT_EQ(unknown, 1u);
    const Json::Value c = p.Capture();
    EXPECT_FALSE(c.isMember("freeze.no_such_key"));
    EXPECT_NEAR(c["freeze.rate"].asDouble(), 0.7, 1e-6);
    EXPECT_NEAR(c["freeze.thaw_rate"].asDouble(), 0.4, 1e-6);
}

TEST(HydrologyPackParticipant, OutOfRangeValueIsClampedWithAWarning)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    CoW::HydrologyPackParticipant p(rig.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(Pack(9.0), r)) << r.mError;
    EXPECT_FALSE(r.mWarnings.empty());
    EXPECT_NEAR(p.Capture()["freeze.rate"].asDouble(), 1.0, 1e-6);   // sidecar max
}

TEST(HydrologyPackParticipant, StalePackGivesExactlyOneBasedOnWarningAndStillApplies)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    CoW::HydrologyPackParticipant p(rig.module);
    Json::Value stale = Pack(0.7);
    stale["basedOn"] = "0123456789abcdef";
    ApplyReport r;
    ASSERT_TRUE(p.Apply(stale, r)) << r.mError;
    ASSERT_EQ(r.mWarnings.size(), 1u);
    EXPECT_NE(r.mWarnings[0].find("basedOn"), std::string::npos);
    EXPECT_NEAR(p.Capture()["freeze.rate"].asDouble(), 0.7, 1e-6);

    // A pack made from Capture() carries the current basedOn: no warning.
    Json::Value fresh = p.Capture();
    ApplyReport r2;
    ASSERT_TRUE(p.Apply(fresh, r2)) << r2.mError;
    EXPECT_TRUE(r2.mWarnings.empty());
}

TEST(HydrologyPackParticipant, PackOfAnotherFormatIsRefusedWholeAndChangesNothing)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    CoW::HydrologyPackParticipant p(rig.module);
    ApplyReport seed;
    ASSERT_TRUE(p.Apply(Pack(0.7), seed)) << seed.mError;
    const Json::Value before = p.Capture();
    const uint64_t hash = rig.module.GetStage().ParametersHash();
    Json::Value other = Pack(0.3);
    other["format"] = "draoi.weather_params";
    ApplyReport r;
    EXPECT_FALSE(p.Apply(other, r));
    EXPECT_FALSE(r.mError.empty());
    EXPECT_EQ(p.Capture(), before);
    EXPECT_EQ(rig.module.GetStage().ParametersHash(), hash);
}

// AC 60: a constraint-breaking pack (routing.release_floor must not exceed routing.release_ceil, default 0.85) is refused
// whole: the good key beside it is not applied and the base values are byte-identical.
TEST(HydrologyPackParticipant, ConstraintBreakingPackIsRefusedWholeAndLeavesTheBaseValuesIdentical)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    CoW::HydrologyPackParticipant p(rig.module);
    ApplyReport seed;
    ASSERT_TRUE(p.Apply(Pack(0.7), seed)) << seed.mError;
    const Json::Value before = p.Capture();
    const uint64_t hash = rig.module.GetStage().ParametersHash();

    Json::Value bad = Pack(0.2);
    bad["routing.release_floor"] = 0.95;   // in range, but above release_ceil
    ApplyReport r;
    EXPECT_FALSE(p.Apply(bad, r));
    EXPECT_FALSE(r.mError.empty());
    EXPECT_EQ(p.Capture(), before);
    EXPECT_EQ(rig.module.GetStage().ParametersHash(), hash);
    const HydrologyParameters after = rig.Live();
    EXPECT_NEAR(after.freezeRate, 0.7f, 1e-6f);   // the good key beside the bad one was not applied
}

TEST(HydrologyPackParticipant, NonObjectPartsAreRefusedWithAMessage)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    CoW::HydrologyPackParticipant p(rig.module);
    const Json::Value before = p.Capture();
    for (const Json::Value& bad : { Json::Value(), Json::Value("text"), Json::Value(7), Json::Value(Json::arrayValue) })
    {
        ApplyReport r;
        EXPECT_FALSE(p.Apply(bad, r));
        EXPECT_FALSE(r.mError.empty());
    }
    EXPECT_EQ(p.Capture(), before);
}

TEST(HydrologyPackParticipant, EmptyDiffPackChangesNothing)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    CoW::HydrologyPackParticipant p(rig.module);
    ApplyReport seed;
    ASSERT_TRUE(p.Apply(Pack(0.7), seed)) << seed.mError;
    const Json::Value before = p.Capture();
    ApplyReport r;
    ASSERT_TRUE(p.Apply(EnvelopeOnly(), r)) << r.mError;
    EXPECT_EQ(p.Capture(), before);
}

TEST(HydrologyPackParticipant, ApplyBeforeTheParametersAreLoadedIsRefused)
{
    PackRig rig(false);   // sidecar never loaded
    CoW::HydrologyPackParticipant p(rig.module);
    ApplyReport r;
    EXPECT_FALSE(p.Apply(Pack(0.7), r));
    EXPECT_FALSE(r.mError.empty());
    EXPECT_TRUE(p.Capture().isObject());
}

TEST(HydrologyPackParticipant, IsReadyFollowsTheSpunUpRevision)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    CoW::HydrologyPackParticipant p(rig.module);
    EXPECT_FALSE(p.IsReady(1));
    rig.SpinUp(1);
    EXPECT_TRUE(p.IsReady(1));
    EXPECT_FALSE(p.IsReady(99));
}

// AC 68 (pack path): an init-only key in a pack is accepted and stored, takes effect at the next Initialise (the running sim
// keeps its own), and the stage logs exactly one Warning listing the deferred key.
TEST(HydrologyPackParticipant, PackWithAnInitOnlyKeyIsAcceptedStoredAndWarnedOnceAsDeferred)
{
    PackRig rig;
    ASSERT_TRUE(rig.loaded);
    rig.SpinUp(1);
    rig.Step(0);
    CoW::HydrologyPackParticipant p(rig.module);
    const float soilBefore = rig.Live().initSoilFraction;
    const float runningSoil = rig.module.GetStage().LastInitialiseParameters().initSoilFraction;
    ASSERT_NE(soilBefore, 0.9f);
    rig.log.Clear();

    Json::Value pack = Pack(0.7);
    pack["init.soil_fraction"] = 0.9;
    ApplyReport r;
    ASSERT_TRUE(p.Apply(pack, r)) << r.mError;
    EXPECT_NEAR(rig.Live().freezeRate, 0.7f, 1e-6f);          // the live key applied
    EXPECT_NEAR(rig.Live().initSoilFraction, 0.9f, 1e-6f);    // the init-only key stored
    EXPECT_NEAR(p.Capture()["init.soil_fraction"].asDouble(), 0.9, 1e-6);
    EXPECT_EQ(1u, rig.log.Warnings("init-only"));             // one Warning, not one per key
    EXPECT_EQ(1u, rig.log.Warnings("init.soil_fraction"));    // and it lists the deferred key

    // The running sim keeps the values it was initialised with; the next Initialise would take the stored one.
    EXPECT_EQ(runningSoil, rig.module.GetStage().LastInitialiseParameters().initSoilFraction);
    rig.Step(CoW::kDaysPerWeek);
    EXPECT_EQ(1u, rig.log.Warnings("init-only"));             // a step adds nothing
}

// ---- AC 61: registration -- the module is the provider, the participant is not the module -------------------------------

namespace
{
CoW::BundleModuleConfig HydroConfig()
{
    return CoW::ParseBundleModuleConfig(R"({"participants":[{"kind":"hydro","module":"HydrologyModule"}]})");
}

CoW::IWorldAssetParticipantProvider* AsProvider(CoW::HydrologyModule& module)
{
    return dynamic_cast<CoW::IWorldAssetParticipantProvider*>(static_cast<Dia::ApplicationFlow::Module*>(&module));
}

// Every object under `v` whose "type_id" is `type` and that has a "config".
void FindConfigs(const Json::Value& v, const char* type, std::vector<Json::Value>& out)
{
    if (v.isObject())
    {
        if (v.isMember("type_id") && v["type_id"].isString() && v["type_id"].asString() == type && v.isMember("config"))
        {
            out.push_back(v["config"]);
        }
        for (const std::string& k : v.getMemberNames()) { FindConfigs(v[k], type, out); }
    }
    else if (v.isArray())
    {
        for (const Json::Value& e : v) { FindConfigs(e, type, out); }
    }
}
}

static_assert(!std::is_base_of_v<Draoi::HexWorld::AssetBundle::IWorldAssetParticipant, CoW::HydrologyModule>,
              "the module must not inherit the participant interface");

TEST(HydrologyParticipantRegistration, ModuleIsAProviderOfTheHydroKind)
{
    CoW::HydrologyModule module{ StringCRC("HydrologyModule") };
    CoW::IWorldAssetParticipantProvider* provider = AsProvider(module);
    ASSERT_NE(provider, nullptr);
    auto* participant = provider->GetParticipant(StringCRC("hydro"));
    ASSERT_NE(participant, nullptr);
    EXPECT_EQ(participant->Kind(), StringCRC("hydro"));
    EXPECT_EQ(participant->PackFormat(), StringCRC(kFormat));
    EXPECT_EQ(provider->GetParticipant(StringCRC("hydro")), participant);   // the same object by reference
}

TEST(HydrologyParticipantRegistration, OtherKindsAreNotProvided)
{
    CoW::HydrologyModule module{ StringCRC("HydrologyModule") };
    CoW::IWorldAssetParticipantProvider* provider = AsProvider(module);
    ASSERT_NE(provider, nullptr);
    for (const char* kind : { "terrain", "weather", "ecology", "start", "" })
        EXPECT_EQ(provider->GetParticipant(StringCRC(kind)), nullptr) << kind;
}

// ParticipantProviderOf resolves by Module::GetTypeId(), which only the module factory sets (SetTypeId is private),
// so a bare module is not found and nullptr is safe. The hydro branch itself is reached through the factory in the
// stage-wiring path; the booted-app test is HexWorldAssetBundleStageWiring.HydrologyProviderIsFoundByTypeIdWhenCreatedByTheFactory.
TEST(HydrologyParticipantRegistration, ParticipantProviderOfIsNullForAnUnregisteredModuleAndForNull)
{
    CoW::HydrologyModule module{ StringCRC("HydrologyModule") };
    Dia::ApplicationFlow::Module* asModule = &module;
    EXPECT_EQ(CoW::ParticipantProviderOf(asModule), nullptr);
    EXPECT_EQ(CoW::ParticipantProviderOf(nullptr), nullptr);
}

TEST(HydrologyParticipantRegistration, HydroKindIsRegistered)
{
    CoW::HydrologyModule module{ StringCRC("HydrologyModule") };
    CoW::ParticipantWiring wiring;
    wiring.Register(HydroConfig(), [&](const std::string& name) -> CoW::IWorldAssetParticipantProvider* {
        return name == "HydrologyModule" ? AsProvider(module) : nullptr;
    });
    ASSERT_EQ(wiring.PresentKinds().size(), 1u);
    EXPECT_EQ(wiring.PresentKinds()[0], "hydro");
    EXPECT_TRUE(wiring.AbsentKinds().empty());
    EXPECT_TRUE(wiring.RefusedKinds().empty());
    auto* registered = wiring.Registry().Find(StringCRC("hydro"));
    ASSERT_NE(registered, nullptr);
    EXPECT_EQ(registered, AsProvider(module)->GetParticipant(StringCRC("hydro")));
}

TEST(HydrologyParticipantRegistration, AbsentModuleMeansNoParticipant)
{
    CoW::ParticipantWiring wiring;
    wiring.Register(HydroConfig(), [](const std::string&) -> CoW::IWorldAssetParticipantProvider* { return nullptr; });
    EXPECT_TRUE(wiring.PresentKinds().empty());
    ASSERT_EQ(wiring.AbsentKinds().size(), 1u);
    EXPECT_EQ(wiring.AbsentKinds()[0], "hydro");
    EXPECT_EQ(wiring.Registry().Find(StringCRC("hydro")), nullptr);
}

TEST(HydrologyParticipantRegistration, ShippedCowMainEntryParsesAndNamesTheRegisteredModule)
{
    const std::string text = ReadRepoText("Cluiche/Assets/CoW/cow_main.diaapp");
    ASSERT_FALSE(text.empty());
    Json::Value doc;
    Json::CharReaderBuilder builder;
    std::string errs;
    std::istringstream in(text);
    ASSERT_TRUE(Json::parseFromStream(builder, in, &doc, &errs)) << errs;

    std::vector<Json::Value> configs;
    FindConfigs(doc, "HexWorldAssetBundleModule", configs);
    ASSERT_EQ(configs.size(), 1u);

    Json::StreamWriterBuilder w;
    w["indentation"] = "";
    const CoW::BundleModuleConfig cfg = CoW::ParseBundleModuleConfig(Json::writeString(w, configs[0]).c_str());
    EXPECT_TRUE(cfg.warnings.empty());
    const CoW::BundleParticipantEntry* hydro = nullptr;
    for (const auto& p : cfg.participants) { if (p.kind == "hydro") { hydro = &p; } }
    ASSERT_NE(hydro, nullptr);
    EXPECT_EQ(hydro->module, "HydrologyModule");
    EXPECT_EQ(StringCRC(hydro->module.c_str()), CoW::HydrologyModule::kTypeId);   // the registered module's type id
}
