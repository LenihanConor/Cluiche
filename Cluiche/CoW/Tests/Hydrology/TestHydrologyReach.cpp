// F6 R-Reach (plan task 22, ACs 23-25, 26a): a 100-year scripted wet/dry/cold/melt cycle on generated worlds must never flood a
// protected cell (Passability::Deep) and must never make the world less reachable under "Deep is water".
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-presets-and-regression.md ("R-Reach")
// Lives in the CoW tests because generated worlds need CoW world generation; the cycle script and DeepBlockingProfile are Draoi.
// SLOW_ prefix: skipped by default runs (see the GoogleTests filter), run with --all.
// Env DIA_REACH_WEEKS (decimal) shortens the played cycle for quick iteration; unset = the full 5,200 weeks.
#include <gtest/gtest.h>

#include "GeneratedHydrologyWorld.h"

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/ScriptedWaterInput.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DraoiHexWorldHydrology/Testing/ReachCycleScript.h>
#include <DraoiHexWorldHydrology/WaterInput.h>
#include <DraoiHexWorldTerrain/ReachabilityValidator.h>
#include <DraoiHexWorldTerrain/SiteRules.h>
#include <DraoiHexWorldTerrain/TerrainFieldContribution.h>
#include <DraoiHexWorldTerrain/TerrainTableNavigationProfile.h>

#include <algorithm>
#include <chrono>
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
