// CoW::WeatherPackParticipant (kind "weather"): the asset-bundle participant over WeatherModule's parameter store.
// Apply takes a weather parameter pack (ParameterFile::ApplyPack semantics); Capture returns the diff pack.
// Suites: WeatherPackParticipant (contract + rules), WeatherPackBeforeTerrain (AC 4 weather half),
// WeatherParticipantRegistration (module is a provider; absent module is skipped).
#include <Modules/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Modules/Weather/WeatherPackParticipant.h>
#include <Modules/HexWorldAssetBundle/BundleModuleConfig.h>
#include <Modules/HexWorldAssetBundle/ParticipantWiring.h>
#include <Shared/HexWorldAssetBundle/IWorldAssetParticipantProvider.h>
#include <DraoiHexWorldAssetBundle/Testing/ParticipantContractTests.h>
#include "WeatherParamTestKit.h"
#include "../WorldStep/WorldStepTestRig.h"

#include <cmath>
#include <memory>
#include <string>
#include <type_traits>

namespace
{
using namespace WeatherParamKit;
using Dia::Core::StringCRC;
using Draoi::HexWorld::AssetBundle::ApplyReport;
using Draoi::HexWorld::AssetBundle::IWorldAssetParticipant;
namespace Contract = Draoi::HexWorld::AssetBundle::Testing;

constexpr const char* kFormat = "draoi.weather_params";

class WeatherProbe : public CoW::WeatherModule
{
public:
    explicit WeatherProbe(const StringCRC& id) : CoW::WeatherModule(id) {}
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

// A started weather module with the shipped sidecar loaded through a counting source and a hand-built world.
struct PackRig
{
    explicit PackRig(bool start = true) : harness(WsTest::Config("weather", 7, true)), module(StringCRC("WeatherModule"))
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.RegisterThreadBuffer();
        l.RegisterSink(&log);
        CoW::WeatherModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.worldSource = &world;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.GetStage().SetRegistry(&WT::TestRegistry());
        module.GetStage().SetSpinupWeeks(kSpinUpWeeks);
        module.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
        if (start)
        {
            module.SetSidecarSource(&source);
            started = module.CallStart() == Dia::ApplicationFlow::StartResult::kReady;
        }
    }
    ~PackRig()
    {
        module.CallStop();
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterSink(&log);
        l.UnregisterThreadBuffer();
    }
    void SpinUp(uint32_t revision)
    {
        module.GetStage().OnWorldComplete(revision);
        module.GetStage().Update();
    }
    Draoi::HexWorld::Weather::WeatherParameters Params() const
    {
        Draoi::HexWorld::Weather::WeatherParameters p;
        module.GetStage().SnapshotParameters(p);
        return p;
    }
    unsigned LogCount(const char* needle)
    {
        Dia::Observation::Log::Logger::Instance().FlushSync();
        unsigned n = 0;
        for (const WthLog::Line& line : log.lines) { if (line.text.find(needle) != std::string::npos) { ++n; } }
        return n;
    }
    WsTest::Harness harness;
    WeatherProbe module;
    CountingSource source;
    FakeWorldSource world;
    FakeHold hold;
    WthLog log;
    bool started = false;
};

Json::Value Pack(double albedo)
{
    Json::Value v(Json::objectValue);
    v["format"] = kFormat;
    v["version"] = 1;
    v["solar.cloud_albedo"] = albedo;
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

// Diff against diff: the same non-envelope keys with floats equal to 1e-6, and the capture carries the envelope.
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

class OwnedWeatherParticipant : public IWorldAssetParticipant
{
public:
    PackRig rig;
    CoW::WeatherPackParticipant inner{ rig.module };
    StringCRC Kind() const override { return inner.Kind(); }
    StringCRC PackFormat() const override { return inner.PackFormat(); }
    bool Apply(const Json::Value& v, ApplyReport& r) override { return inner.Apply(v, r); }
    Json::Value Capture() const override { return inner.Capture(); }
    bool IsReady(uint32_t rev) const override { return inner.IsReady(rev); }
};

Contract::ParticipantContractFactory MakeWeatherFactory()
{
    Contract::ParticipantContractFactory f;
    f.mName = "weather";
    f.mCreate = [] { return std::unique_ptr<IWorldAssetParticipant>(new OwnedWeatherParticipant()); };
    f.mDefaultsEquivalent = EnvelopeOnly();
    f.mValue = Pack(0.55);
    f.mSecondValue = Pack(0.45);
    Json::Value bad = Pack(0.5);
    bad["format"] = "cow.not_weather";
    f.mBadValue = bad;
    f.mRevision = 1;
    f.mInitialise = [](IWorldAssetParticipant& p, uint32_t rev) { static_cast<OwnedWeatherParticipant&>(p).rig.SpinUp(rev); };
    f.mEquals = &DiffEquals;
    return f;
}
}

DRAOI_PARTICIPANT_CONTRACT_TESTS(WeatherPackParticipantContract)
INSTANTIATE_TEST_SUITE_P(WeatherPackParticipant, WeatherPackParticipantContract,
    ::testing::Values(MakeWeatherFactory()), ParticipantContractNameGenerator);

TEST(WeatherPackParticipant, KindIsWeatherAndPackFormatMatchesTheSidecar)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    EXPECT_EQ(p.Kind(), StringCRC("weather"));
    EXPECT_EQ(p.PackFormat(), StringCRC(p.Capture()["format"].asString().c_str()));
}

TEST(WeatherPackParticipant, CaptureOfUntouchedParametersIsEnvelopeOnly)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    const Json::Value c = p.Capture();
    ASSERT_TRUE(c.isObject());
    for (const std::string& k : c.getMemberNames()) { EXPECT_TRUE(IsEnvelopeKey(k)) << k; }
    EXPECT_TRUE(c.isMember("basedOn"));
}

TEST(WeatherPackParticipant, ApplyShowsInCaptureAtOnceAndInTheNextStepsParameters)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    const float before = rig.Params().cloudAlbedo;
    ApplyReport r;
    ASSERT_TRUE(p.Apply(Pack(0.55), r)) << r.mError;
    EXPECT_EQ(r.mWarnings.size(), 1u);   // the hand-written pack has no basedOn: the one staleness warning, nothing else
    if (!r.mWarnings.empty()) { EXPECT_EQ(r.mWarnings[0].find("basedOn"), 0u) << r.mWarnings[0]; }
    EXPECT_NEAR(p.Capture()["solar.cloud_albedo"].asDouble(), 0.55, 1e-6);
    EXPECT_NEAR(rig.Params().cloudAlbedo, 0.55f, 1e-6f);
    EXPECT_NE(before, rig.Params().cloudAlbedo);
    EXPECT_EQ(rig.source.reads, 1u);   // the sidecar is not read again
}

TEST(WeatherPackParticipant, OutOfRangeValueIsClampedWithAWarning)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(Pack(5.0), r)) << r.mError;
    EXPECT_FALSE(r.mWarnings.empty());
    EXPECT_NEAR(p.Capture()["solar.cloud_albedo"].asDouble(), 0.6, 1e-6);   // sidecar max
}

TEST(WeatherPackParticipant, UnknownKeyIsDroppedWithAWarningAndTheRestApplies)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    Json::Value pack = Pack(0.55);
    pack["solar.no_such_key"] = 1.0;
    ApplyReport r;
    ASSERT_TRUE(p.Apply(pack, r)) << r.mError;
    ASSERT_EQ(r.mWarnings.size(), 2u);   // the missing basedOn, then the unknown key
    unsigned unknown = 0;
    for (const std::string& w : r.mWarnings) { if (w.find("solar.no_such_key") != std::string::npos) { ++unknown; } }
    EXPECT_EQ(unknown, 1u);
    const Json::Value c = p.Capture();
    EXPECT_FALSE(c.isMember("solar.no_such_key"));
    EXPECT_NEAR(c["solar.cloud_albedo"].asDouble(), 0.55, 1e-6);
}

TEST(WeatherPackParticipant, StalePackGivesExactlyOneBasedOnWarningAndStillApplies)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    Json::Value stale = Pack(0.55);
    stale["basedOn"] = "0123456789abcdef";
    ApplyReport r;
    ASSERT_TRUE(p.Apply(stale, r)) << r.mError;
    ASSERT_EQ(r.mWarnings.size(), 1u);
    EXPECT_NE(r.mWarnings[0].find("basedOn"), std::string::npos);
    EXPECT_NEAR(p.Capture()["solar.cloud_albedo"].asDouble(), 0.55, 1e-6);

    // A pack made from Capture() carries the current basedOn: no warning.
    Json::Value fresh = p.Capture();
    ApplyReport r2;
    ASSERT_TRUE(p.Apply(fresh, r2)) << r2.mError;
    EXPECT_TRUE(r2.mWarnings.empty());
}

TEST(WeatherPackParticipant, PackOfAnotherFormatIsRefusedWholeAndChangesNothing)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    ApplyReport seed;
    ASSERT_TRUE(p.Apply(Pack(0.55), seed)) << seed.mError;
    const Json::Value before = p.Capture();
    const uint64_t hash = rig.module.GetStage().ParametersHash();
    Json::Value other = Pack(0.45);
    other["format"] = "cow.ecology_params";
    ApplyReport r;
    EXPECT_FALSE(p.Apply(other, r));
    EXPECT_FALSE(r.mError.empty());
    EXPECT_EQ(p.Capture(), before);
    EXPECT_EQ(rig.module.GetStage().ParametersHash(), hash);
}

TEST(WeatherPackParticipant, NonObjectPartsAreRefusedWithAMessage)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    const Json::Value before = p.Capture();
    for (const Json::Value& bad : { Json::Value(), Json::Value("text"), Json::Value(7), Json::Value(Json::arrayValue) })
    {
        ApplyReport r;
        EXPECT_FALSE(p.Apply(bad, r));
        EXPECT_FALSE(r.mError.empty());
    }
    EXPECT_EQ(p.Capture(), before);
}

TEST(WeatherPackParticipant, EmptyDiffPackChangesNothing)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    ApplyReport seed;
    ASSERT_TRUE(p.Apply(Pack(0.55), seed)) << seed.mError;
    const Json::Value before = p.Capture();
    ApplyReport r;
    ASSERT_TRUE(p.Apply(EnvelopeOnly(), r)) << r.mError;
    EXPECT_EQ(p.Capture(), before);
}

TEST(WeatherPackParticipant, ApplyBeforeTheParametersAreLoadedIsRefused)
{
    PackRig rig(false);   // never started: no sidecar read, store not loaded
    CoW::WeatherPackParticipant p(rig.module);
    ApplyReport r;
    EXPECT_FALSE(p.Apply(Pack(0.55), r));
    EXPECT_FALSE(r.mError.empty());
    EXPECT_TRUE(p.Capture().isObject());
}

TEST(WeatherPackParticipant, IsReadyFollowsTheSpunUpRevision)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    EXPECT_FALSE(p.IsReady(1));
    rig.SpinUp(1);
    EXPECT_TRUE(p.IsReady(1));
    EXPECT_FALSE(p.IsReady(2));
}

// ---- AC 4 weather half: a pack applied before terrain is the one weather initialises with ---------------------------

TEST(WeatherPackBeforeTerrain, PackAppliedBeforeTheWorldIsAnnouncedIsWhatWeatherSpinsUpWith)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(Pack(0.55), r)) << r.mError;
    const Json::Value applied = p.Capture();

    rig.SpinUp(1);   // WorldGenerationComplete -> OnWorldComplete -> spin-up

    ASSERT_TRUE(p.IsReady(1));
    EXPECT_TRUE(DiffEquals(applied, p.Capture()));
    EXPECT_NEAR(p.Capture()["solar.cloud_albedo"].asDouble(), 0.55, 1e-6);
    EXPECT_EQ(rig.source.reads, 1u);                       // the sidecar was read once, at start, never again
    EXPECT_EQ(rig.LogCount("spin-up start for world 1"), 1u);   // exactly one initialisation for the load

    // The spin-up ran on the pack's values: it matches a reference run with them, not one with the defaults.
    Draoi::HexWorld::Weather::WeatherParameters withPack = rig.Params();
    const CoW::Weather::WeatherSnapshot snap = rig.module.GetStage().GetSnapshot();
    ASSERT_NE(snap.fields, nullptr);
    RefSim packed(withPack);
    EXPECT_TRUE(WT::SameFields(packed.sim.Fields(), *snap.fields));
    Draoi::HexWorld::Weather::WeatherParameters defaults = withPack;
    defaults.cloudAlbedo = 0.4f;
    RefSim plain(defaults);
    EXPECT_FALSE(WT::SameFields(plain.sim.Fields(), *snap.fields));
}

TEST(WeatherPackBeforeTerrain, PackAppliedAfterSpinUpDoesNotRespinAndShowsInCapture)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    rig.SpinUp(1);
    ApplyReport r;
    ASSERT_TRUE(p.Apply(Pack(0.45), r)) << r.mError;
    EXPECT_NEAR(p.Capture()["solar.cloud_albedo"].asDouble(), 0.45, 1e-6);
    EXPECT_TRUE(p.IsReady(1));
    EXPECT_EQ(rig.source.reads, 1u);
    EXPECT_EQ(rig.LogCount("spin-up start for world 1"), 1u);
}

// ---- Registration: the module is the provider, the participant is not the module --------------------------------------

namespace
{
CoW::BundleModuleConfig WeatherConfig()
{
    return CoW::ParseBundleModuleConfig(R"({"participants":[{"kind":"weather","module":"WeatherModule"}]})");
}

CoW::IWorldAssetParticipantProvider* AsProvider(CoW::WeatherModule& module)
{
    return dynamic_cast<CoW::IWorldAssetParticipantProvider*>(static_cast<Dia::ApplicationFlow::Module*>(&module));
}
}

static_assert(!std::is_base_of_v<Draoi::HexWorld::AssetBundle::IWorldAssetParticipant, CoW::WeatherModule>,
              "the module must not inherit the participant interface");

TEST(WeatherParticipantRegistration, ModuleIsAProviderOfTheWeatherKind)
{
    CoW::WeatherModule module{ StringCRC("WeatherModule") };
    CoW::IWorldAssetParticipantProvider* provider = AsProvider(module);
    ASSERT_NE(provider, nullptr);
    auto* participant = provider->GetParticipant(StringCRC("weather"));
    ASSERT_NE(participant, nullptr);
    EXPECT_EQ(participant->Kind(), StringCRC("weather"));
    EXPECT_EQ(provider->GetParticipant(StringCRC("weather")), participant);   // the same object by reference
}

TEST(WeatherParticipantRegistration, OtherKindsAreNotProvided)
{
    CoW::WeatherModule module{ StringCRC("WeatherModule") };
    CoW::IWorldAssetParticipantProvider* provider = AsProvider(module);
    ASSERT_NE(provider, nullptr);
    for (const char* kind : { "terrain", "ecology", "hydro", "start", "" })
        EXPECT_EQ(provider->GetParticipant(StringCRC(kind)), nullptr) << kind;
}

TEST(WeatherParticipantRegistration, WeatherKindIsRegistered)
{
    CoW::WeatherModule module{ StringCRC("WeatherModule") };
    CoW::ParticipantWiring wiring;
    wiring.Register(WeatherConfig(), [&](const std::string& name) -> CoW::IWorldAssetParticipantProvider* {
        return name == "WeatherModule" ? AsProvider(module) : nullptr;
    });
    ASSERT_EQ(wiring.PresentKinds().size(), 1u);
    EXPECT_EQ(wiring.PresentKinds()[0], "weather");
    EXPECT_TRUE(wiring.AbsentKinds().empty());
    EXPECT_TRUE(wiring.RefusedKinds().empty());
    auto* registered = wiring.Registry().Find(StringCRC("weather"));
    ASSERT_NE(registered, nullptr);
    EXPECT_EQ(registered, AsProvider(module)->GetParticipant(StringCRC("weather")));
}

TEST(WeatherParticipantRegistration, AbsentModuleMeansNoParticipant)
{
    CoW::ParticipantWiring wiring;
    wiring.Register(WeatherConfig(), [](const std::string&) -> CoW::IWorldAssetParticipantProvider* { return nullptr; });
    EXPECT_TRUE(wiring.PresentKinds().empty());
    ASSERT_EQ(wiring.AbsentKinds().size(), 1u);
    EXPECT_EQ(wiring.AbsentKinds()[0], "weather");
    EXPECT_EQ(wiring.Registry().Find(StringCRC("weather")), nullptr);
}

TEST(WeatherPackParticipant, IsReadyForRevisionZeroIsFalseBeforeAndAfterSpinUp)
{
    PackRig rig;
    ASSERT_TRUE(rig.started);
    CoW::WeatherPackParticipant p(rig.module);
    EXPECT_FALSE(p.IsReady(0));   // revision 0 means no world: weather never reports ready for it
    EXPECT_FALSE(p.IsReady(1));
    rig.SpinUp(3);
    EXPECT_FALSE(p.IsReady(0));
    EXPECT_FALSE(p.IsReady(2));   // an older revision than the one spun up is not ready either (equality, not >=)
    EXPECT_TRUE(p.IsReady(3));
    EXPECT_FALSE(p.IsReady(4));
    EXPECT_TRUE(p.IsReady(3));    // stays true
}
