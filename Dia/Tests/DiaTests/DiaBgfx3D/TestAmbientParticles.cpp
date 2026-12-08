// TestAmbientParticles.cpp - Particles feature task 1: DensityField, kind table, fixed step loop,
// determinism (AC 7) and the budget skeleton (AC 1). Spawning/advance arrive in tasks 2/3, so the
// budget check here only proves the pool bound holds over the step loop.

#include <gtest/gtest.h>
#include <DiaBgfx3D/AmbientParticles.h>

using namespace Dia::Bgfx3D;

namespace
{
    const float kStep = 1.0f / 60.0f;
}

TEST(AmbientParticlesDensity, SampleNearestInsideRect)
{
    const float v[6] = { 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f };   // 3 x 2
    DensityField f;
    f.values = v; f.width = 3; f.height = 2;
    f.originX = 10.0f; f.originY = 20.0f; f.cellW = 2.0f; f.cellH = 4.0f;
    EXPECT_FLOAT_EQ(0.1f, f.Sample(10.0f, 20.0f));
    EXPECT_FLOAT_EQ(0.1f, f.Sample(11.9f, 23.9f));
    EXPECT_FLOAT_EQ(0.2f, f.Sample(12.0f, 20.0f));
    EXPECT_FLOAT_EQ(0.3f, f.Sample(15.9f, 21.0f));
    EXPECT_FLOAT_EQ(0.4f, f.Sample(10.5f, 24.0f));
    EXPECT_FLOAT_EQ(0.6f, f.Sample(15.9f, 27.9f));
}

TEST(AmbientParticlesDensity, SampleOutsideIsZero)
{
    const float v[4] = { 1, 1, 1, 1 };
    DensityField f;
    f.values = v; f.width = 2; f.height = 2;
    f.originX = 0; f.originY = 0; f.cellW = 1; f.cellH = 1;
    EXPECT_EQ(0.0f, f.Sample(-0.01f, 0.5f));
    EXPECT_EQ(0.0f, f.Sample(0.5f, -0.01f));
    EXPECT_EQ(0.0f, f.Sample(2.0f, 0.5f));
    EXPECT_EQ(0.0f, f.Sample(0.5f, 2.0f));
    EXPECT_EQ(1.0f, f.Sample(1.99f, 1.99f));
}

TEST(AmbientParticlesDensity, NullOrEmptyIsZero)
{
    DensityField none;
    EXPECT_EQ(0.0f, none.Sample(0.0f, 0.0f));
    const float v[1] = { 1.0f };
    DensityField zeroWidth;
    zeroWidth.values = v; zeroWidth.width = 0; zeroWidth.height = 1;
    EXPECT_EQ(0.0f, zeroWidth.Sample(0.0f, 0.0f));
}

TEST(AmbientParticlesKinds, ConfigureInRangeAccepted)
{
    AmbientParticles p;
    for (uint32_t i = 0; i < AmbientParticles::kMaxKinds; ++i)
    {
        EXPECT_FALSE(p.IsConfigured(i));
        p.Configure(i, ParticleKindParams());
        EXPECT_TRUE(p.IsConfigured(i));
    }
}

TEST(AmbientParticlesKinds, OutOfRangeKindIsRejectedWithoutCrash)
{
    AmbientParticles p;
    p.Configure(AmbientParticles::kMaxKinds, ParticleKindParams());
    p.Configure(0xFFFFFFFFu, ParticleKindParams());
    DensityField d;
    p.SetDensity(AmbientParticles::kMaxKinds, d);
    EXPECT_FALSE(p.IsConfigured(AmbientParticles::kMaxKinds));
    EXPECT_EQ(0u, p.LiveCount(AmbientParticles::kMaxKinds));
    EXPECT_EQ(0u, p.LiveCount(0xFFFFFFFFu));
    p.Update(1.0f);   // still healthy
}

TEST(AmbientParticlesKinds, KindsMayShareAShape)
{
    AmbientParticles p;
    ParticleKindParams rain; rain.shape = ParticleShape::Streak;
    ParticleKindParams hail = rain;
    p.Configure(0, rain);
    p.Configure(1, hail);
    EXPECT_TRUE(p.IsConfigured(0));
    EXPECT_TRUE(p.IsConfigured(1));
}

TEST(AmbientParticlesKinds, ReconfigureWithZeroAndLargeMaxLive)
{
    AmbientParticles p;
    ParticleKindParams k;
    k.maxLive = 0;
    p.Configure(2, k);
    k.maxLive = 100;
    p.Configure(2, k);
    k.maxLive = 10;
    p.Configure(2, k);
    EXPECT_EQ(0u, p.LiveCount(2));
}

TEST(AmbientParticlesStep, SingleStepPerSixtieth)
{
    AmbientParticles p;
    p.Update(kStep);
    EXPECT_EQ(1u, p.StepCount());
}

TEST(AmbientParticlesStep, SubStepDtAccumulates)
{
    AmbientParticles p;
    p.Update(kStep * 0.5f);
    EXPECT_EQ(0u, p.StepCount());
    p.Update(kStep * 0.5f);
    EXPECT_EQ(1u, p.StepCount());
}

TEST(AmbientParticlesStep, StepCappedAtFivePerUpdate)
{
    AmbientParticles p;
    p.Update(1.0f);
    EXPECT_EQ(5u, p.StepCount());
    p.Update(1.0f);
    EXPECT_EQ(10u, p.StepCount());
}

TEST(AmbientParticlesStep, NonPositiveDtDoesNothing)
{
    AmbientParticles p;
    p.Update(0.0f);
    p.Update(-1.0f);
    EXPECT_EQ(0u, p.StepCount());
}

TEST(AmbientParticlesDeterminism, OneThirtiethEqualsTwoSixtieths)
{
    AmbientParticles a, b;
    a.SetSeed(1234);
    b.SetSeed(1234);
    a.Update(1.0f / 30.0f);
    b.Update(kStep);
    b.Update(kStep);
    EXPECT_EQ(2u, a.StepCount());
    EXPECT_EQ(a.StepCount(), b.StepCount());
    EXPECT_EQ(a.RngState(), b.RngState());
}

TEST(AmbientParticlesDeterminism, SeedIsStable)
{
    AmbientParticles a, b;
    a.SetSeed(77);
    b.SetSeed(77);
    EXPECT_EQ(a.RngState(), b.RngState());
    a.SetSeed(78);
    EXPECT_NE(a.RngState(), b.RngState());
    a.SetSeed(0);   // zero seed must not wedge the generator
    EXPECT_NE(0u, a.RngState());
}

TEST(AmbientParticlesBudget, LiveNeverExceedsMaxLiveOverManySteps)
{
    AmbientParticles p;
    ParticleKindParams k;
    k.maxLive = 16;
    k.spawnPerStep = 4;
    p.Configure(0, k);
    for (int i = 0; i < 10000; ++i)
    {
        p.Update(kStep);
        ASSERT_LE(p.LiveCount(0), k.maxLive);
    }
    EXPECT_EQ(10000u, p.StepCount());
}
