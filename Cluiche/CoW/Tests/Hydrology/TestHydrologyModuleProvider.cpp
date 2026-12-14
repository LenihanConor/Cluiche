// Hydrology F3 Task 15: the A5 -> A4 provider (ACs 4 provider half, 41, 42 equality half, 43). The provider hands Weather copies of
// the COMMITTED week; the working set a step is filling never leaks.
#include "HydrologyStageTestFixture.h"

#include <algorithm>

#include <DraoiHexWorldHydrology/HydrologySnapshot.h>
#include <World/Hydrology/HydrologyInputsProvider.h>

namespace
{
using Draoi::HexWorld::Hydrology::HydrologySnapshot;
using Draoi::HexWorld::Weather::HydrologyInputs;

// Stands in for Weather's Capture/Run: Capture copies through the provider, Run only reads the copy.
struct FakeWeatherConsumer
{
    bool Capture(CoW::Weather::IHydrologyInputsProvider& p) { return p.GetInputs(latched); }
    float RunSum() const
    {
        float s = 0.0f;
        for (uint32_t i = 0; i < latched.surfaceWetness.Size(); ++i) { s += latched.surfaceWetness[i] + latched.openWater[i]; }
        return s;
    }
    HydrologyInputs latched;
};

bool SameInputs(const HydrologyInputs& a, const HydrologyInputs& b)
{
    return a.present == b.present && a.glacierCheckWeek == b.glacierCheckWeek && a.glacierSnowFloor == b.glacierSnowFloor &&
           SameArray(a.surfaceWetness, b.surfaceWetness) && SameArray(a.openWater, b.openWater) &&
           SameArray(a.glacierEligible, b.glacierEligible);
}

class HydrologyModuleProviderTest : public HydrologyStageTest
{
protected:
    HydrologyModuleProviderTest() : provider(stage) {}
    CoW::Hydrology::HydrologyInputsProvider provider;
};
}

// AC 41: nothing to give before the first world is ready, and `out` is left untouched.
TEST_F(HydrologyModuleProviderTest, ReturnsFalseBeforeFirstWorldAndLeavesOutUntouched)
{
    HydrologyInputs out;
    out.glacierCheckWeek = 99;
    out.glacierSnowFloor = 0.77f;
    EXPECT_FALSE(provider.GetInputs(out));
    EXPECT_FALSE(out.present);
    EXPECT_EQ(0u, out.surfaceWetness.Size());
    EXPECT_EQ(99u, out.glacierCheckWeek);
    EXPECT_EQ(0.77f, out.glacierSnowFloor);
}

// AC 41: after spin-up (committed state exists, no step yet) the provider already answers.
TEST_F(HydrologyModuleProviderTest, AnswersOnceTheWorldIsReady)
{
    SpinUp(1);
    HydrologyInputs out;
    ASSERT_TRUE(provider.GetInputs(out));
    EXPECT_TRUE(out.present);
    EXPECT_EQ(kN, out.surfaceWetness.Size());
    EXPECT_EQ(kN, out.openWater.Size());
    EXPECT_EQ(kN, out.glacierEligible.Size());
}

// AC 41 + 42 equality half: values are the committed fields (copies, not views), surfaceWetness equals the snapshot per cell.
TEST_F(HydrologyModuleProviderTest, CopiesCommittedFieldsAndSurfaceWetnessEqualsSnapshot)
{
    SpinUp(1);
    Step(0);
    Step(CoW::kDaysPerWeek);
    const HydrologySimulation* sim = stage.CommittedSim();
    ASSERT_NE(nullptr, sim);
    HydrologyInputs out;
    ASSERT_TRUE(provider.GetInputs(out));

    const HydrologySnapshot snap(*sim, stage.LastLatchedParameters());
    ASSERT_EQ(snap.GetCellCount(), out.surfaceWetness.Size());
    bool anyWet = false;
    for (uint32_t i = 0; i < snap.GetCellCount(); ++i)
    {
        EXPECT_EQ(snap.SurfaceWetness(i), out.surfaceWetness[i]) << i;
        EXPECT_EQ(snap.OpenWater(i), out.openWater[i]) << i;
        EXPECT_EQ(snap.GlacierEligible(i) ? 1 : 0, static_cast<int>(out.glacierEligible[i])) << i;
        anyWet = anyWet || out.surfaceWetness[i] > 0.0f;
    }
    EXPECT_TRUE(anyWet) << "the grid must have some wetness or the equality proves nothing";
    EXPECT_NE(&sim->Fields().openWater[0], &out.openWater[0]);
    EXPECT_NE(static_cast<const void*>(&sim->Fields().glacierEligible[0]), static_cast<const void*>(&out.glacierEligible[0]));
}

// AC 41 + 43: a step that has captured and run but not committed does not change what the provider returns, and what an earlier
// Capture copied never changes; the output moves only at Commit.
TEST_F(HydrologyModuleProviderTest, OutputChangesOnlyAtCommitNeverDuringRun)
{
    SpinUp(1);
    Step(0);
    FakeWeatherConsumer consumer;
    ASSERT_TRUE(consumer.Capture(provider));
    HydrologyInputs before;
    ASSERT_TRUE(provider.GetInputs(before));
    const float sumBefore = consumer.RunSum();

    std::fill(view.water.begin(), view.water.end(), 3.0f);   // the next step would change the working set a lot
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(CoW::kDaysPerWeek));
    EXPECT_EQ(sumBefore, consumer.RunSum());                 // Weather's Run reads its copy, not the sim
    stage.Run(exec);

    HydrologyInputs during;
    ASSERT_TRUE(provider.GetInputs(during));
    EXPECT_TRUE(SameInputs(before, during)) << "the working set leaked into the provider during Run: present " << (before.present == during.present)
        << " week " << (before.glacierCheckWeek == during.glacierCheckWeek) << " floor " << (before.glacierSnowFloor == during.glacierSnowFloor)
        << " wet " << SameArray(before.surfaceWetness, during.surfaceWetness) << " open " << SameArray(before.openWater, during.openWater)
        << " elig " << SameArray(before.glacierEligible, during.glacierEligible);
    EXPECT_TRUE(SameInputs(before, consumer.latched));
    EXPECT_EQ(sumBefore, consumer.RunSum());

    stage.Commit();
    HydrologyInputs after;
    ASSERT_TRUE(provider.GetInputs(after));
    EXPECT_FALSE(SameInputs(before, after)) << "Commit must publish the new week";
    EXPECT_TRUE(SameInputs(before, consumer.latched)) << "a copy taken earlier is not rewritten by Commit";
    const HydrologySnapshot snap(*stage.CommittedSim(), stage.LastLatchedParameters());
    for (uint32_t i = 0; i < kN; ++i) { EXPECT_EQ(snap.SurfaceWetness(i), after.surfaceWetness[i]) << i; }
}

// AC 4 provider half: the shipped defaults, then the next latch follows changed parameters (not before).
TEST_F(HydrologyModuleProviderTest, GlacierParametersAreTheDefaultsAndFollowTheNextLatch)
{
    SpinUp(1);
    HydrologyInputs out;
    ASSERT_TRUE(provider.GetInputs(out));
    EXPECT_EQ(26u, out.glacierCheckWeek);
    EXPECT_FLOAT_EQ(0.2f, out.glacierSnowFloor);

    Step(0);
    ASSERT_TRUE(provider.GetInputs(out));
    EXPECT_EQ(26u, out.glacierCheckWeek);
    EXPECT_FLOAT_EQ(0.2f, out.glacierSnowFloor);

    HydrologyParameters changed = params;
    changed.glacierCheckWeek = 30;
    changed.glacierSnowFloor = 0.35f;
    stage.SetParametersForTest(changed);
    ASSERT_TRUE(provider.GetInputs(out));
    EXPECT_EQ(26u, out.glacierCheckWeek) << "parameters are latched at Capture, not read live";
    EXPECT_FLOAT_EQ(0.2f, out.glacierSnowFloor);

    Step(CoW::kDaysPerWeek);   // the next latch
    ASSERT_TRUE(provider.GetInputs(out));
    EXPECT_EQ(30u, out.glacierCheckWeek);
    EXPECT_FLOAT_EQ(0.35f, out.glacierSnowFloor);
}

// FillWeatherInputs: an uninitialised sim gives false and an untouched out.
TEST(HydrologyModuleProviderFill, UninitialisedSimReturnsFalse)
{
    HydrologySimulation sim;
    HydrologyParameters p;
    HydrologyInputs out;
    out.glacierCheckWeek = 7;
    EXPECT_FALSE(CoW::Hydrology::FillWeatherInputs(sim, p, out));
    EXPECT_FALSE(out.present);
    EXPECT_EQ(7u, out.glacierCheckWeek);
}
