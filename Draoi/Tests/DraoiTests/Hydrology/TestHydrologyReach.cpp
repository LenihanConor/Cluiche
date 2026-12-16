// F6 R-Reach support: DeepBlockingProfile (AC 26, 26a). Deep is water (impassable); Frozen, Wet, Fordable, Dry pass.
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <DraoiHexWorldHydrology/Testing/ReachCycleScript.h>
#include <DraoiHexWorldTerrain/ReachabilityValidator.h>
#include <DraoiHexWorldTerrain/Testing/TestProfiles.h>
#include <DraoiHexWorldTerrain/Testing/ValidationTestWorlds.h>

#include <vector>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;
namespace T = Draoi::HexWorld::Testing;

namespace
{
    // Satisfied when 'to' is reachable from 'from' under the injected profile.
    class ReachGuarantee final : public IWorldGuarantee
    {
    public:
        ReachGuarantee(uint32_t from, uint32_t to) : mFrom(from), mTo(to) {}
        Dia::Core::StringCRC GetId() const override { return Dia::Core::StringCRC("Test.Reach"); }
        GuaranteeResult Check(const ValidationContext& c) const override
        {
            GuaranteeResult r;
            r.satisfied = c.navigation.IsReachable(mFrom, mTo);
            return r;
        }
    private:
        uint32_t mFrom, mTo;
    };

    bool Passes(const WorldStructure& w, const INavigationProfile& p, uint32_t from, uint32_t to)
    {
        ReachGuarantee g(from, to);
        ValidationParams params;
        params.AddProfile(&p);
        params.AddGuarantee(&g);
        return ReachabilityValidator::Validate(w, params).passed;
    }

    // 9x9 all-land world; the 6 hex neighbours of the centre (4,4) take 'ring', everything else is Dry.
    bool RingWorldPasses(Passability ring)
    {
        const WorldStructure w = T::MakeAllLandWorld(9, 9);
        const uint32_t centre = T::Idx(w, 4, 4);
        std::vector<uint8_t> pass(81, static_cast<uint8_t>(Passability::Dry));
        for (uint32_t c = 0; c < 81; ++c)
            if (T::HexSteps(w, c, centre) == 1) pass[c] = static_cast<uint8_t>(ring);
        T::AllowWaterProfile base("Base");
        DeepBlockingProfile profile(&base, pass.data(), 81);
        return Passes(w, profile, T::Idx(w, 0, 0), centre);
    }
}

TEST(HydrologyReachDecorator, AC26_BlocksDeepAndPassesTheOtherKinds)
{
    const WorldStructure w = T::MakeAllLandWorld(5, 1);
    const Passability kinds[5] = { Passability::Dry, Passability::Wet, Passability::Fordable, Passability::Deep, Passability::Frozen };
    T::AllowWaterProfile base("Base");
    DeepBlockingProfile profile(&base, kinds, 5);
    auto costs = profile.CreateCostProvider(w);
    const Dia::Geometry2D::CellCoord from{ 0, 0 };
    for (int x = 0; x < 5; ++x)
    {
        const float cost = costs->GetCost(from, Dia::Geometry2D::CellCoord{ x, 0 });
        if (kinds[x] == Passability::Deep) EXPECT_LT(cost, 0.0f) << "Deep must be impassable";
        else EXPECT_GE(cost, 0.0f) << "kind " << x << " must be passable";
    }
    EXPECT_EQ(profile.GetId(), base.GetId());
}

TEST(HydrologyReachDecorator, AC26_DeepRingMakesRegionUnreachable)
{
    EXPECT_FALSE(RingWorldPasses(Passability::Deep));
}

TEST(HydrologyReachDecorator, AC26_NonDeepRingsLeaveRegionReachable)
{
    EXPECT_TRUE(RingWorldPasses(Passability::Fordable));
    EXPECT_TRUE(RingWorldPasses(Passability::Dry));
    EXPECT_TRUE(RingWorldPasses(Passability::Frozen));
    EXPECT_TRUE(RingWorldPasses(Passability::Wet));
}

// AC 26a: in a basinsFromLakesOnly world a protected (crossing) lake cell derives Fordable, so Deep-as-water still reaches it.
TEST(HydrologyReachDecorator, AC26a_ProtectedLakeCellIsFordableAndReachable)
{
    HydrologyTerrain t = MakeLakesOnlyWorld();
    ASSERT_TRUE(t.basinsFromLakesOnly);
    const uint32_t crossing = TestGridDetail::Idx(t, 1, 2), unprotected = TestGridDetail::Idx(t, 1, 3);
    t.isProtected[crossing] = 1;
    HydrologySimulation sim;
    HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(sim.Initialise(t, params, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
    EXPECT_EQ(static_cast<Passability>(sim.Fields().passability[crossing]), Passability::Fordable);
    EXPECT_EQ(static_cast<Passability>(sim.Fields().passability[unprotected]), Passability::Deep);

    const WorldStructure w = T::MakeAllLandWorld(t.width, t.height);
    T::AllowWaterProfile base("Base");
    DeepBlockingProfile profile(&base, sim);
    const uint32_t start = T::Idx(w, 1, 0);
    EXPECT_TRUE(Passes(w, profile, start, crossing));
    EXPECT_FALSE(Passes(w, profile, start, unprotected));   // non-vacuous: an unprotected Deep lake cell is water
}

// R-Reach cycle script shape (the generated-world run lives in the game-side tests, which own world generation).
TEST(HydrologyReachScript, CycleIs5200WeeksInElevenPhases)
{
    HydrologyPreset preset;
    std::string error;
    ASSERT_TRUE(BuildReachCyclePreset(preset, &error)) << error;
    EXPECT_EQ(preset.TotalWeeks(), kReachCycleWeeks);
    EXPECT_EQ(preset.TotalWeeks(), 5200u);
    EXPECT_EQ(preset.phases.Size(), kReachCyclePhases);
    EXPECT_LE(preset.phases.Size(), kMaxPresetPhases);
    for (uint32_t i = 0; i < preset.phases.Size(); ++i)
        EXPECT_TRUE(preset.phases[i].temperature.present) << "phase " << i << " must set temperature explicitly";
}
