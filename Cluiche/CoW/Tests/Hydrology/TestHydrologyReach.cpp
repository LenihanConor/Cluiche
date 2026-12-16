// F6 R-Reach (plan task 22, ACs 23-25, 26a): a 100-year scripted wet/dry/cold/melt cycle on generated worlds must never flood a
// protected cell (Passability::Deep) and must never make the world less reachable under "Deep is water".
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-presets-and-regression.md ("R-Reach")
// Lives in the CoW tests because generated worlds need CoW world generation; the cycle script and DeepBlockingProfile are Draoi.
// SLOW_ prefix: skipped by default runs (see the GoogleTests filter), run with --all.
// Env DIA_REACH_WEEKS (decimal) shortens the played cycle for quick iteration; unset = the full 5,200 weeks.
#include <gtest/gtest.h>

#include "GeneratedHydrologyWorld.h"

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyFieldContribution.h>
#include <DraoiHexWorldHydrology/HydrologyPresetApply.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/ScriptedWaterInput.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestPresets.h>
#include <DraoiHexWorldHydrology/Testing/ReachCycleScript.h>
#include <DraoiHexWorldHydrology/WaterInput.h>
#include <DraoiHexWorldTerrain/ReachabilityValidator.h>
#include <DraoiHexWorldTerrain/SiteRules.h>
#include <DraoiHexWorldTerrain/TerrainFieldContribution.h>
#include <DraoiHexWorldTerrain/TerrainTableNavigationProfile.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;

constexpr uint32_t kSpinUpWeeks = 52;
constexpr uint32_t kWeeksPerYear = 52;
constexpr uint32_t kMaxReferenceCells = 24;   // protected cells sampled as reach targets

fs::path FindRepoRoot()
{
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        if (fs::exists(dir / "Cluiche/Assets/CoW/Global/WorldGen/Presets", ec)) { return dir; }
        if (dir == dir.parent_path()) { break; }
        dir = dir.parent_path();
    }
    return {};
}

uint32_t PlayedWeeks()
{
    if (const char* e = std::getenv("DIA_REACH_WEEKS"))
    {
        const long v = std::atol(e);
        if (v > 0 && static_cast<uint32_t>(v) < kReachCycleWeeks) { return static_cast<uint32_t>(v); }
    }
    return kReachCycleWeeks;
}

// Every sampled protected cell must be reachable from the first one (the reference). Violations are the unreachable ones.
class ProtectedReachGuarantee final : public IWorldGuarantee
{
public:
    explicit ProtectedReachGuarantee(std::vector<uint32_t> cells) : mCells(std::move(cells)) {}
    Dia::Core::StringCRC GetId() const override { return Dia::Core::StringCRC("Test.ProtectedReach"); }
    GuaranteeResult Check(const ValidationContext& c) const override
    {
        GuaranteeResult r;
        r.satisfied = true;
        for (size_t i = 1; i < mCells.size(); ++i)
        {
            if (!c.navigation.IsReachable(mCells[0], mCells[i])) { r.satisfied = false; r.violatingCells.Add(mCells[i]); }
        }
        return r;
    }
private:
    std::vector<uint32_t> mCells;
};

// One generated world kept alive with its field source (the cycle's selectors read terrain.elevation from the session).
struct ReachWorld
{
    CoW::WorldGeneration::TestSession session;
    std::unique_ptr<TerrainFieldSource> source;
    WorldCellFields fields;
    HydrologyTerrain terrain;
    std::string error;

    bool Build(uint64_t seed, const char* preset, const char* presetDir)
    {
        if (!CoW::Testing::GenerateIntoSession(session, seed, "Small", preset, presetDir, error)) { return false; }
        source = std::make_unique<TerrainFieldSource>(session);
        source->AddProtectedKindsFrom(session.GetGuaranteeSpec());
        RegisterTerrainFields(fields, *source);
        Dia::Core::Containers::String256 err;
        if (!CoW::Hydrology::BuildHydrologyTerrain(session.World(), fields, Draoi::HexWorld::Testing::ShippedBiomeRegistry(), nullptr,
                                                   terrain, err))
        {
            error = err.AsCStr();
            return false;
        }
        return true;
    }
};

// The guarantees the world's own validation runs (the spec's entries, the registry's, and the protected-reach rule).
struct GuaranteeSet
{
    std::vector<std::unique_ptr<IWorldGuarantee>> owned;
    std::vector<const IWorldGuarantee*> all;

    GuaranteeSet(const WorldGenSession& s, std::vector<uint32_t> protectedSample)
    {
        for (const GuaranteeEntry& entry : s.GetGuaranteeSpec().guarantees)
        {
            std::unique_ptr<IWorldGuarantee> rule = MakeSiteRule(entry);
            if (entry.type == GuaranteeRuleType::VariantCover && !static_cast<const VariantCoverGuarantee&>(*rule).AppliesTo(s.World()))
                continue;
            all.push_back(rule.get());
            owned.push_back(std::move(rule));
        }
        for (const IWorldGuarantee* g : s.Registry().Guarantees()) { all.push_back(g); }
        owned.push_back(std::make_unique<ProtectedReachGuarantee>(std::move(protectedSample)));
        all.push_back(owned.back().get());
    }
};

// F6 R-Balance (plan task 23): weekly |error| <= 1e-4 * max(in, out, 1); cumulative |sum error| < 1e-3 * cumulative throughput.
struct BalanceTracker
{
    double worstRel = 0.0;          // worst weekly |error| / max(in, out, 1)
    uint32_t worstWeek = 0;
    double cumErr = 0.0, cumIn = 0.0;
    uint32_t weeks = 0, weekFailures = 0;
    uint32_t firstFailWeek = 0;
    double firstFailErr = 0.0, firstFailScale = 0.0;

    void Add(const WaterTotals& t, uint32_t week)
    {
        const double out = t.seaOut + t.etOut + t.drawOut + t.basinEvapOut;
        const double scale = std::max({ t.in, out, 1.0 });
        const double rel = std::abs(t.error) / scale;
        if (rel > worstRel) { worstRel = rel; worstWeek = week; }
        if (std::abs(t.error) > 1e-4 * scale)
        {
            if (++weekFailures == 1) { firstFailWeek = week; firstFailErr = t.error; firstFailScale = scale; }
        }
        cumErr += t.error;
        cumIn += t.in;
        ++weeks;
    }
    double DriftRatio() const { return cumIn > 0.0 ? std::abs(cumErr) / cumIn : std::abs(cumErr); }

    void Report(const char* tag, const char* preset, const char* what, double sec) const
    {
        std::printf("[%s] %s %s: %u weeks, %.1f s, worst weekly rel err %.3e (week %u), cum err %.3e / throughput %.3e = %.3e, weekly failures %u\n",
                    tag, preset, what, weeks, sec, worstRel, worstWeek, cumErr, cumIn, DriftRatio(), weekFailures);
    }
    void Expect(const char* preset, const char* what) const
    {
        EXPECT_EQ(weekFailures, 0u) << preset << " " << what << ": first weekly failure at week " << firstFailWeek << " error "
                                    << firstFailErr << " scale " << firstFailScale;
        EXPECT_LT(std::abs(cumErr), 1e-3 * cumIn) << preset << " " << what << ": cumulative drift " << cumErr << " vs throughput " << cumIn;
    }
};

uint32_t ShortenedWeeks(uint32_t total)
{
    if (const char* e = std::getenv("DIA_REACH_WEEKS"))
    {
        const long v = std::atol(e);
        if (v > 0 && static_cast<uint32_t>(v) < total) { return static_cast<uint32_t>(v); }
    }
    return total;
}

uint32_t FindingCount(const ValidationResult& r)
{
    uint32_t n = 0;
    for (const GuaranteeResult& g : r.guarantees) { n += g.satisfied ? 0u : 1u; n += g.violatingCells.Size(); }
    return n;
}

// Describes where `now` is worse than `base` ("" = no new finding): a guarantee newly unsatisfied or with more violating cells.
std::string NewFindings(const ValidationResult& base, const ValidationResult& now)
{
    if (base.guarantees.Size() != now.guarantees.Size()) { return "guarantee count changed"; }
    std::string out;
    for (unsigned i = 0; i < now.guarantees.Size(); ++i)
    {
        const GuaranteeResult& b = base.guarantees[i];
        const GuaranteeResult& n = now.guarantees[i];
        if ((b.satisfied && !n.satisfied) || n.violatingCells.Size() > b.violatingCells.Size())
        {
            out += "guarantee#" + std::to_string(i) + " satisfied " + (b.satisfied ? "1" : "0") + "->" + (n.satisfied ? "1" : "0") +
                   " violating " + std::to_string(b.violatingCells.Size()) + "->" + std::to_string(n.violatingCells.Size()) + "; ";
        }
    }
    return out;
}
}

TEST(SLOW_HydrologyReach, ReachLongRun)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty()) << "repo root not found from " << __FILE__;
    const std::string presetDir = (root / "Cluiche/Assets/CoW/Global/WorldGen/Presets").string();
    const uint32_t weeks = PlayedWeeks();
    const BiomeRegistry& reg = Draoi::HexWorld::Testing::ShippedBiomeRegistry();
    const HydrologyParameters params = MakeTestParameters(reg);
    std::printf("[R-Reach] playing %u of %u cycle weeks per preset\n", weeks, kReachCycleWeeks);

    const char* const presets[] = { "default", "continental", "archipelago", "highlands" };
    for (const char* preset : presets)
    {
        SCOPED_TRACE(preset);
        const auto t0 = std::chrono::steady_clock::now();
        ReachWorld world;
        ASSERT_TRUE(world.Build(1, preset, presetDir.c_str())) << world.error;
        const WorldStructure& w = world.session.World();
        const uint32_t n = static_cast<uint32_t>(world.terrain.biome.Size());

        // Protected cells (terrain flags) and corridor-site cells (sites of the corridor node kind).
        std::vector<uint32_t> protectedCells, corridorCells;
        const uint32_t corridorKind = world.session.Registry().NodeKinds().corridor.Value();
        for (uint32_t c = 0; c < n; ++c)
        {
            if (world.terrain.isProtected[c] != 0) { protectedCells.push_back(c); }
            const SitesAtCell sites = w.sites.At(c);
            for (uint32_t i = 0; i < sites.Size(); ++i)
            {
                if (sites[i].kindCrc == corridorKind) { corridorCells.push_back(c); break; }
            }
        }
        std::vector<uint32_t> sample;
        for (uint32_t i = 0; i < kMaxReferenceCells && !protectedCells.empty(); ++i)
        {
            sample.push_back(protectedCells[static_cast<size_t>(i) * protectedCells.size() / kMaxReferenceCells]);
            if (sample.size() >= protectedCells.size()) break;
        }
        sample.erase(std::unique(sample.begin(), sample.end()), sample.end());

        HydrologySimulation sim;
        Dia::Core::Containers::String256 err;
        ASSERT_TRUE(sim.Initialise(world.terrain, params, reg, err)) << err.AsCStr();

        HydrologyPreset cycle;
        std::string perr;
        ASSERT_TRUE(BuildReachCyclePreset(cycle, &perr)) << perr;
        SelectorError serr;
        ASSERT_TRUE(cycle.selectors.Resolve(world.fields, n, serr)) << serr.item.AsCStr();
        ScriptedWaterInput script;
        Dia::Core::Containers::String256 berr;
        ASSERT_TRUE(script.Build(cycle, cycle.selectors, world.fields, berr)) << berr.AsCStr();
        ASSERT_EQ(script.TotalWeeks(), kReachCycleWeeks);

        const TerrainTableNavigationProfile base(world.session.Rules());
        const GuaranteeSet guarantees(world.session, sample);
        ValidationParams plainParams;
        plainParams.AddProfile(&base);
        for (const IWorldGuarantee* g : guarantees.all) { plainParams.AddGuarantee(g); }
        const ValidationResult baseline = ReachabilityValidator::Validate(w, plainParams);
        std::printf("[R-Reach] %s: cells %u, protected %zu (sampled %zu), corridor-site cells %zu, baseline findings %u (passed=%d)\n",
                    preset, n, protectedCells.size(), sample.size(), corridorCells.size(), FindingCount(baseline), baseline.passed ? 1 : 0);

        Dia::ParallelExecutor::SerialExecutor ex;
        FixedWaterInput neutral(n);
        ASSERT_TRUE(neutral.SetConstant(0.02f, 0.4f));
        for (uint32_t i = 0; i < kSpinUpWeeks; ++i) { sim.Step(params, neutral.ForWeek(i), ex); }

        const DeepBlockingProfile deepBlocking(&base, sim);
        ValidationParams deepParams;
        deepParams.AddProfile(&deepBlocking);
        for (const IWorldGuarantee* g : guarantees.all) { deepParams.AddGuarantee(g); }

        uint32_t deepProtectedWeeks = 0, validateRuns = 0, validateFailures = 0;
        uint32_t maxDeep = 0, maxFlooded = 0;
        for (uint32_t week = 0; week < weeks; ++week)
        {
            sim.Step(params, script.ForWeek(week, sim), ex);
            const HydrologyFields& f = sim.Fields();

            uint32_t badCell = 0xFFFFFFFFu;
            const char* badKind = "";
            uint32_t deepCount = 0, floodedCount = 0;
            for (uint32_t c = 0; c < n; ++c)
            {
                deepCount += f.passability[c] == static_cast<uint8_t>(Passability::Deep) ? 1u : 0u;
                floodedCount += f.flooded[c] != 0 ? 1u : 0u;
            }
            maxDeep = std::max(maxDeep, deepCount);
            maxFlooded = std::max(maxFlooded, floodedCount);
            for (uint32_t c : protectedCells)
            {
                if (f.passability[c] == static_cast<uint8_t>(Passability::Deep)) { badCell = c; badKind = "protected"; break; }
            }
            if (badCell == 0xFFFFFFFFu)
            {
                for (uint32_t c : corridorCells)
                {
                    if (f.passability[c] == static_cast<uint8_t>(Passability::Deep)) { badCell = c; badKind = "corridor-site"; break; }
                }
            }
            if (badCell != 0xFFFFFFFFu)
            {
                ++deepProtectedWeeks;
                if (deepProtectedWeeks == 1)
                    ADD_FAILURE() << preset << ": " << badKind << " cell " << badCell << " is Deep at cycle week " << week;
            }

            if (week % kWeeksPerYear == 0)
            {
                ++validateRuns;
                const ValidationResult now = ReachabilityValidator::Validate(w, deepParams);
                const std::string worse = NewFindings(baseline, now);
                if (!worse.empty())
                {
                    ++validateFailures;
                    if (validateFailures == 1)
                        ADD_FAILURE() << preset << ": validator finds new problems at cycle week " << week << ": " << worse;
                }
            }
        }
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("[R-Reach] %s: %.1f s, protected/corridor Deep weeks %u, validator runs %u (worse %u), peak Deep cells %u, peak flooded %u\n",
                    preset, sec, deepProtectedWeeks, validateRuns, validateFailures, maxDeep, maxFlooded);
        EXPECT_EQ(deepProtectedWeeks, 0u);
        EXPECT_EQ(validateFailures, 0u);
    }
}

// F6 R-Balance (task 23, AC 20 World Generation half): the R-Reach 100-year cycle on the four Small presets, seed 1.
TEST(SLOW_HydrologyBalance, GeneratedSmallWorldsHundredYears)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty()) << "repo root not found from " << __FILE__;
    const std::string presetDir = (root / "Cluiche/Assets/CoW/Global/WorldGen/Presets").string();
    const BiomeRegistry& reg = Draoi::HexWorld::Testing::ShippedBiomeRegistry();
    const HydrologyParameters params = MakeTestParameters(reg);

    const char* const presets[] = { "default", "continental", "archipelago", "highlands" };
    for (const char* preset : presets)
    {
        SCOPED_TRACE(preset);
        const auto t0 = std::chrono::steady_clock::now();
        ReachWorld world;
        ASSERT_TRUE(world.Build(1, preset, presetDir.c_str())) << world.error;
        const uint32_t n = static_cast<uint32_t>(world.terrain.biome.Size());

        HydrologySimulation sim;
        Dia::Core::Containers::String256 err;
        ASSERT_TRUE(sim.Initialise(world.terrain, params, reg, err)) << err.AsCStr();

        HydrologyPreset cycle;
        std::string perr;
        ASSERT_TRUE(BuildReachCyclePreset(cycle, &perr)) << perr;
        SelectorError serr;
        ASSERT_TRUE(cycle.selectors.Resolve(world.fields, n, serr)) << serr.item.AsCStr();
        ScriptedWaterInput script;
        Dia::Core::Containers::String256 berr;
        ASSERT_TRUE(script.Build(cycle, cycle.selectors, world.fields, berr)) << berr.AsCStr();
        const uint32_t weeks = ShortenedWeeks(script.TotalWeeks());

        Dia::ParallelExecutor::SerialExecutor ex;
        BalanceTracker bal;
        FixedWaterInput neutral(n);
        ASSERT_TRUE(neutral.SetConstant(0.02f, 0.4f));
        for (uint32_t i = 0; i < kSpinUpWeeks; ++i)
        {
            sim.Step(params, neutral.ForWeek(i), ex);
            bal.Add(sim.LastTotals(), i);
        }
        for (uint32_t week = 0; week < weeks; ++week)
        {
            sim.Step(params, script.ForWeek(week, sim), ex);
            bal.Add(sim.LastTotals(), kSpinUpWeeks + week);
        }
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        bal.Report("R-Balance", preset, "reach cycle", sec);
        bal.Expect(preset, "reach cycle");
    }
}

// The four shipped-equivalent presets (inline copies) applied to the generated Small worlds, balance checked every week.
TEST(SLOW_HydrologyBalance, ShippedPresetsOnGeneratedWorlds)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty()) << "repo root not found from " << __FILE__;
    const std::string presetDir = (root / "Cluiche/Assets/CoW/Global/WorldGen/Presets").string();
    const BiomeRegistry& reg = Draoi::HexWorld::Testing::ShippedBiomeRegistry();
    const HydrologyParameters params = MakeTestParameters(reg);

    const struct { const char* name; const char* json; } shipped[] = {
        { "melt_pulse", kMeltPulseJson }, { "wet_then_dry", kWetThenDryJson },
        { "ice_age", kIceAgeJson }, { "flash_flood_fords", kFlashFloodFordsJson } };
    const char* const presets[] = { "default", "continental", "archipelago", "highlands" };
    std::vector<std::string> notApplicable;
    for (const char* preset : presets)
    {
        ReachWorld world;
        ASSERT_TRUE(world.Build(1, preset, presetDir.c_str())) << world.error;
        const uint32_t n = static_cast<uint32_t>(world.terrain.biome.Size());
        for (const auto& sp : shipped)
        {
            SCOPED_TRACE(std::string(preset) + "/" + sp.name);
            const auto t0 = std::chrono::steady_clock::now();
            HydrologySimulation sim;
            Dia::Core::Containers::String256 err;
            ASSERT_TRUE(sim.Initialise(world.terrain, params, reg, err)) << err.AsCStr();

            // Local field set: terrain fields plus hydro.* over this simulation (hydro readers point into `sim`).
            WorldCellFields fields;
            RegisterTerrainFields(fields, *world.source);
            HydrologyFieldSource hydroSource(&sim);
            RegisterHydrologyFields(fields, hydroSource);

            HydrologyPreset loaded;
            std::string lerr;
            ASSERT_TRUE(LoadTestPreset(sp.json, loaded, &lerr)) << lerr;
            SelectorError serr;
            const Dia::Geometry2D::HexTopology topo(world.terrain.width, world.terrain.height);
            ASSERT_TRUE(loaded.selectors.Resolve(fields, topo, serr)) << "resolve " << serr.item.AsCStr();
            std::string counts;
            for (uint32_t s = 0; s < loaded.selectors.SelectorCount(); ++s)
            {
                counts += std::string(loaded.selectors.SelectorName(s)) + "=" + std::to_string(loaded.selectors.ResolvedCount(s)) + " ";
            }
            const HydrologyPresetResult res = ApplyHydrologyPreset(sim, loaded, loaded.selectors, world.terrain, params);
            if (!res.ok)
            {
                // Spec "Selectors and world independence": a preset needing a feature the world lacks fails apply, naming the
                // selector (here: exactly the zero-cell case), and changes nothing. Recorded as not applicable.
                EXPECT_STREQ(res.error.key.AsCStr(), "dry_basins") << "unexpected apply failure: " << res.error.reason.AsCStr();
                EXPECT_NE(std::string(res.error.reason.AsCStr()).find("selects no cells"), std::string::npos) << res.error.reason.AsCStr();
                std::printf("[R-Balance] %s %s: NOT APPLICABLE (%s: %s)\n", preset, sp.name, res.error.key.AsCStr(), res.error.reason.AsCStr());
                notApplicable.push_back(std::string(sp.name) + " on " + preset);
                continue;
            }
            ScriptedWaterInput script;
            Dia::Core::Containers::String256 berr;
            ASSERT_TRUE(script.Build(loaded, loaded.selectors, fields, berr)) << berr.AsCStr();
            const uint32_t weeks = ShortenedWeeks(script.TotalWeeks());

            Dia::ParallelExecutor::SerialExecutor ex;
            BalanceTracker bal;
            for (uint32_t week = 0; week < weeks; ++week)
            {
                sim.Step(params, script.ForWeek(week, sim), ex);
                bal.Add(sim.LastTotals(), week);
            }
            const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("[R-Balance] %s/%s selectors: %s\n", preset, sp.name, counts.c_str());
            bal.Report("R-Balance", preset, sp.name, sec);
            bal.Expect(preset, sp.name);
        }
    }
    std::printf("[R-Balance] not applicable pairs: %zu\n", notApplicable.size());
    const std::vector<std::string> expected = { "wet_then_dry on archipelago", "wet_then_dry on highlands" };
    EXPECT_EQ(notApplicable, expected);
}
