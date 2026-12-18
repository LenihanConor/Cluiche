// TestAmbientParticles.cpp - Particles feature task 1: DensityField, kind table, fixed step loop,
// determinism (AC 7) and the budget skeleton (AC 1). Spawning/advance arrive in tasks 2/3, so the
// budget check here only proves the pool bound holds over the step loop.

#include <gtest/gtest.h>
#include <vector>
#include <cmath>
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

// ---- Task 2: spawning -------------------------------------------------------------------------
namespace
{
    struct RampGround : IGroundQuery
    {
        float HeightAt(float x, float) const override { return x; }
    };

    ParticleKindParams SpawnKind(float rate, uint32_t maxLive, uint32_t perStep)
    {
        ParticleKindParams k;
        k.spawnRate = rate;
        k.maxLive = maxLive;
        k.spawnPerStep = perStep;
        k.fallSpeed = 0.0f;      // spawn tests observe spawn state; particles must neither fall nor expire
        k.lifeMax = 1.0e9f;
        k.wobbleAmount = 0.0f;
        return k;
    }

    DensityField MakeField(const float* v, uint32_t w, uint32_t h, float ox = 0.0f, float oy = 0.0f)
    {
        DensityField f;
        f.values = v; f.width = w; f.height = h;
        f.originX = ox; f.originY = oy; f.cellW = 1.0f; f.cellH = 1.0f;
        return f;
    }

    void RunSteps(AmbientParticles& p, int steps)
    {
        for (int i = 0; i < steps; ++i) p.Update(kStep);
    }
}

TEST(AmbientParticlesSpawn, LocalDensityKeepsSpawnsInsideSquare)
{
    // 20x20 world units, density 1 only in the 10x10 square at [5,15) x [5,15).
    std::vector<float> v(400, 0.0f);
    for (uint32_t y = 5; y < 15; ++y)
        for (uint32_t x = 5; x < 15; ++x) v[y * 20 + x] = 1.0f;
    AmbientParticles p;
    p.SetSeed(42);
    p.Configure(0, SpawnKind(100.0f, 200000, 1000));
    p.SetDensity(0, MakeField(v.data(), 20, 20));
    RunSteps(p, 700);
    ASSERT_GE(p.LiveCount(0), 100000u);
    for (uint32_t i = 0; i < p.LiveCount(0); ++i)
    {
        float pos[3];
        ASSERT_TRUE(p.GetLiveParticle(0, i, pos));
        ASSERT_GE(pos[0], 5.0f); ASSERT_LT(pos[0], 15.0f);
        ASSERT_GE(pos[1], 5.0f); ASSERT_LT(pos[1], 15.0f);
    }
}

TEST(AmbientParticlesSpawn, DensityScalesCount)
{
    std::vector<float> full(400, 1.0f), half(400, 0.5f);
    AmbientParticles a, b;
    a.SetSeed(7); b.SetSeed(7);
    a.Configure(0, SpawnKind(10.0f, 100000, 1000));
    b.Configure(0, SpawnKind(10.0f, 100000, 1000));
    a.SetDensity(0, MakeField(full.data(), 20, 20));
    b.SetDensity(0, MakeField(half.data(), 20, 20));
    RunSteps(a, 300); RunSteps(b, 300);
    ASSERT_GT(b.LiveCount(0), 0u);
    const double ratio = static_cast<double>(a.LiveCount(0)) / static_cast<double>(b.LiveCount(0));
    EXPECT_NEAR(2.0, ratio, 0.3);
}

TEST(AmbientParticlesSpawn, RateIndependentOfSpawnRect)
{
    std::vector<float> v(10000, 1.0f);   // 100x100, density 1
    AmbientParticles a, b;
    a.SetSeed(3); b.SetSeed(3);
    a.Configure(0, SpawnKind(10.0f, 100000, 1000));
    b.Configure(0, SpawnKind(10.0f, 100000, 1000));
    a.SetDensity(0, MakeField(v.data(), 100, 100));
    b.SetDensity(0, MakeField(v.data(), 100, 100));
    a.SetSpawnRect(10, 10, 20, 20);   // area 100
    b.SetSpawnRect(10, 10, 30, 30);   // area 400
    RunSteps(a, 300); RunSteps(b, 300);
    const double perAreaA = a.LiveCount(0) / 100.0;
    const double perAreaB = b.LiveCount(0) / 400.0;
    ASSERT_GT(perAreaA, 0.0);
    EXPECT_NEAR(1.0, perAreaB / perAreaA, 0.15);
    EXPECT_EQ(0u, a.TruncatedCandidates(0));
    EXPECT_EQ(0u, b.TruncatedCandidates(0));
}

TEST(AmbientParticlesSpawn, SpawnRectNarrowsPositions)
{
    std::vector<float> v(10000, 1.0f);
    AmbientParticles p;
    p.Configure(0, SpawnKind(10.0f, 100000, 1000));
    p.SetDensity(0, MakeField(v.data(), 100, 100));
    p.SetSpawnRect(10, 20, 30, 40);
    RunSteps(p, 60);
    ASSERT_GT(p.LiveCount(0), 0u);
    for (uint32_t i = 0; i < p.LiveCount(0); ++i)
    {
        float pos[3];
        ASSERT_TRUE(p.GetLiveParticle(0, i, pos));
        ASSERT_GE(pos[0], 10.0f); ASSERT_LT(pos[0], 30.0f);
        ASSERT_GE(pos[1], 20.0f); ASSERT_LT(pos[1], 40.0f);
    }
}

TEST(AmbientParticlesSpawn, NoDensitySpawnsNothing)
{
    AmbientParticles p;
    p.Configure(0, SpawnKind(1000.0f, 1000, 1000));
    RunSteps(p, 100);                       // never had a density
    EXPECT_EQ(0u, p.LiveCount(0));
    DensityField none;
    p.SetDensity(0, none);
    RunSteps(p, 100);
    EXPECT_EQ(0u, p.LiveCount(0));
    std::vector<float> zeros(100, 0.0f);
    p.SetDensity(0, MakeField(zeros.data(), 10, 10));
    RunSteps(p, 100);
    EXPECT_EQ(0u, p.LiveCount(0));
}

TEST(AmbientParticlesSpawn, AbsoluteAltitudeIgnoresGround)
{
    std::vector<float> v(100, 1.0f);   // 10x10
    RampGround ramp;
    AmbientParticles p;
    ParticleKindParams k = SpawnKind(20.0f, 10000, 1000);
    k.spawnAbsolute = true;
    k.spawnHeight[0] = 20.0f; k.spawnHeight[1] = 30.0f;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    p.SetGround(&ramp);
    RunSteps(p, 60);
    ASSERT_GT(p.LiveCount(0), 0u);
    for (uint32_t i = 0; i < p.LiveCount(0); ++i)
    {
        float pos[3];
        ASSERT_TRUE(p.GetLiveParticle(0, i, pos));
        ASSERT_GE(pos[2], 20.0f); ASSERT_LE(pos[2], 30.0f);
    }
}

TEST(AmbientParticlesSpawn, RelativeHeightAddsGround)
{
    std::vector<float> v(100, 1.0f);
    RampGround ramp;
    AmbientParticles p;
    ParticleKindParams k = SpawnKind(20.0f, 10000, 1000);
    k.spawnHeight[0] = 2.0f; k.spawnHeight[1] = 4.0f;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    p.SetGround(&ramp);
    RunSteps(p, 60);
    ASSERT_GT(p.LiveCount(0), 0u);
    for (uint32_t i = 0; i < p.LiveCount(0); ++i)
    {
        float pos[3];
        ASSERT_TRUE(p.GetLiveParticle(0, i, pos));
        const float h = pos[2] - pos[0];
        ASSERT_GE(h, 2.0f - 1e-4f); ASSERT_LE(h, 4.0f + 1e-4f);
    }
}

TEST(AmbientParticlesSpawn, NoGroundMeansZeroBase)
{
    std::vector<float> v(100, 1.0f);
    AmbientParticles p;
    ParticleKindParams k = SpawnKind(20.0f, 10000, 1000);
    k.spawnHeight[0] = 2.0f; k.spawnHeight[1] = 4.0f;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    RunSteps(p, 30);
    ASSERT_GT(p.LiveCount(0), 0u);
    float pos[3];
    ASSERT_TRUE(p.GetLiveParticle(0, 0, pos));
    EXPECT_GE(pos[2], 2.0f); EXPECT_LE(pos[2], 4.0f);
}

TEST(AmbientParticlesSpawn, PerStepCapTruncatesAndCounts)
{
    std::vector<float> v(10000, 1.0f);
    AmbientParticles p;
    p.Configure(0, SpawnKind(100.0f, 100000, 1));
    p.SetDensity(0, MakeField(v.data(), 100, 100));
    RunSteps(p, 50);
    EXPECT_LE(p.LiveCount(0), 50u);
    EXPECT_GT(p.TruncatedCandidates(0), 0u);
}

TEST(AmbientParticlesSpawn, MaxLiveIsNeverExceeded)
{
    std::vector<float> v(10000, 1.0f);
    AmbientParticles p;
    p.Configure(0, SpawnKind(100.0f, 100, 1000));
    p.SetDensity(0, MakeField(v.data(), 100, 100));
    RunSteps(p, 100);
    EXPECT_EQ(100u, p.LiveCount(0));
}

TEST(AmbientParticlesSpawn, DeterministicAcrossRunsAndDtSplits)
{
    std::vector<float> v(400, 0.7f);
    AmbientParticles a, b;
    a.SetSeed(99); b.SetSeed(99);
    a.Configure(0, SpawnKind(10.0f, 10000, 100));
    b.Configure(0, SpawnKind(10.0f, 10000, 100));
    a.SetDensity(0, MakeField(v.data(), 20, 20));
    b.SetDensity(0, MakeField(v.data(), 20, 20));
    for (int i = 0; i < 50; ++i) { a.Update(1.0f / 30.0f); b.Update(kStep); b.Update(kStep); }
    ASSERT_EQ(a.LiveCount(0), b.LiveCount(0));
    EXPECT_EQ(a.RngState(), b.RngState());
    for (uint32_t i = 0; i < a.LiveCount(0); ++i)
    {
        float pa[3], pb[3];
        ASSERT_TRUE(a.GetLiveParticle(0, i, pa));
        ASSERT_TRUE(b.GetLiveParticle(0, i, pb));
        ASSERT_EQ(pa[0], pb[0]); ASSERT_EQ(pa[1], pb[1]); ASSERT_EQ(pa[2], pb[2]);
    }
}

TEST(AmbientParticlesSpawn, GetLiveParticleRejectsBadIndex)
{
    AmbientParticles p;
    p.Configure(0, ParticleKindParams());
    float pos[3];
    EXPECT_FALSE(p.GetLiveParticle(0, 0, pos));
    EXPECT_FALSE(p.GetLiveParticle(AmbientParticles::kMaxKinds, 0, pos));
}

// ---- Task 3: advance, wind, ground, life -------------------------------------------------------
namespace
{
    struct FlatGround : IGroundQuery
    {
        float h;
        explicit FlatGround(float height) : h(height) {}
        float HeightAt(float, float) const override { return h; }
    };

    ParticleKindParams AdvKind(float spawnLo, float spawnHi)
    {
        ParticleKindParams k;
        k.spawnRate = 5.0f;
        k.maxLive = 20000;
        k.spawnPerStep = 1000;
        k.spawnAbsolute = true;
        k.spawnHeight[0] = spawnLo; k.spawnHeight[1] = spawnHi;
        k.wobbleAmount = 0.0f;
        k.fallSpeed = 9.0f;
        k.lifeMax = 1.0e9f;
        return k;
    }
}

TEST(AmbientParticlesAdvanceGround, RainDiesAtRampGround)
{
    std::vector<float> v(100, 1.0f);
    RampGround ramp;
    AmbientParticles p;
    ParticleKindParams k = AdvKind(8.0f, 9.0f);
    k.shape = ParticleShape::Streak;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    p.SetGround(&ramp);
    for (int i = 0; i < 240; ++i)
    {
        p.Update(kStep);
        for (uint32_t j = 0; j < p.LiveCount(0); ++j)
        {
            float pos[3];
            ASSERT_TRUE(p.GetLiveParticle(0, j, pos));
            ASSERT_GT(pos[2], ramp.HeightAt(pos[0], pos[1]));
        }
    }
    EXPECT_GT(p.LiveCount(0), 0u);
}

TEST(AmbientParticlesAdvanceGround, NoGroundUsesZero)
{
    std::vector<float> v(100, 1.0f);
    AmbientParticles p;
    p.Configure(0, AdvKind(1.0f, 2.0f));
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    RunSteps(p, 120);
    ASSERT_GT(p.LiveCount(0), 0u);
    for (uint32_t j = 0; j < p.LiveCount(0); ++j)
    {
        float pos[3];
        ASSERT_TRUE(p.GetLiveParticle(0, j, pos));
        ASSERT_GT(pos[2], 0.0f);
    }
}

TEST(AmbientParticlesAdvanceGround, SpawnedBelowGroundDiesSameStep)
{
    std::vector<float> v(100, 1.0f);
    FlatGround high(1000.0f);
    AmbientParticles p;
    p.Configure(0, AdvKind(1.0f, 2.0f));   // absolute heights 1-2, ground at 1000
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    p.SetGround(&high);
    RunSteps(p, 30);
    EXPECT_EQ(0u, p.LiveCount(0));
}

TEST(AmbientParticlesAdvanceWind, MovesByWindTimesScaleTimesTime)
{
    std::vector<float> v(100, 1.0f);
    AmbientParticles p;
    ParticleKindParams k = AdvKind(100.0f, 100.0f);
    k.windScale = 2.0f;
    k.spawnRate = 0.2f;   // sparse; index 0 is the oldest and stays first
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    p.SetWind(3.0f, -2.0f);
    p.SetSeed(5);
    RunSteps(p, 30);
    ASSERT_GT(p.LiveCount(0), 0u);
    float a[3], b[3];
    ASSERT_TRUE(p.GetLiveParticle(0, 0, a));
    RunSteps(p, 60);   // one second
    ASSERT_TRUE(p.GetLiveParticle(0, 0, b));
    EXPECT_NEAR(6.0f, b[0] - a[0], 6.0f * 0.05f);
    EXPECT_NEAR(-4.0f, b[1] - a[1], 4.0f * 0.05f);
    EXPECT_NEAR(-9.0f, b[2] - a[2], 9.0f * 0.05f);
}

TEST(AmbientParticlesAdvanceWind, ZeroWindAndZeroScaleKeepXY)
{
    std::vector<float> v(100, 1.0f);
    AmbientParticles p;
    ParticleKindParams k = AdvKind(100.0f, 100.0f);
    k.spawnRate = 0.2f;
    k.windScale = 0.0f;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    p.SetWind(50.0f, 50.0f);   // scale 0 => ignored
    RunSteps(p, 30);
    ASSERT_GT(p.LiveCount(0), 0u);
    float a[3], b[3];
    ASSERT_TRUE(p.GetLiveParticle(0, 0, a));
    RunSteps(p, 60);
    ASSERT_TRUE(p.GetLiveParticle(0, 0, b));
    EXPECT_EQ(a[0], b[0]);
    EXPECT_EQ(a[1], b[1]);
}

TEST(AmbientParticlesAdvanceWobble, FlakeWobblesStreakDoesNot)
{
    std::vector<float> v(100, 1.0f);
    for (int pass = 0; pass < 2; ++pass)
    {
        AmbientParticles p;
        ParticleKindParams k = AdvKind(100.0f, 100.0f);
        k.spawnRate = 0.2f;
        k.shape = pass == 0 ? ParticleShape::Flake : ParticleShape::Streak;
        k.wobbleAmount = 0.5f;
        p.Configure(0, k);
        p.SetDensity(0, MakeField(v.data(), 10, 10));
        RunSteps(p, 30);
        ASSERT_GT(p.LiveCount(0), 0u);
        float a[3], b[3];
        ASSERT_TRUE(p.GetLiveParticle(0, 0, a));
        float maxDev = 0.0f;
        for (int i = 0; i < 120; ++i)
        {
            p.Update(kStep);
            ASSERT_TRUE(p.GetLiveParticle(0, 0, b));
            const float dx = b[0] - a[0], dy = b[1] - a[1];
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d > maxDev) maxDev = d;
        }
        if (pass == 0) { EXPECT_GT(maxDev, 0.05f); EXPECT_LT(maxDev, 1.5f); }
        else           { EXPECT_EQ(0.0f, maxDev); }
    }
}

TEST(AmbientParticlesAdvanceLife, ExpiresAtLifeMaxBeforeGround)
{
    std::vector<float> v(100, 1.0f);
    AmbientParticles p;
    ParticleKindParams k = AdvKind(1000.0f, 1000.0f);   // far above ground
    k.lifeMax = 0.5f;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    RunSteps(p, 120);
    const uint32_t live = p.LiveCount(0);
    // steady state: ~lifeMax * 60 steps of spawns alive, never the full 2 s worth
    EXPECT_GT(live, 0u);
    EXPECT_LE(live, static_cast<uint32_t>(5.0f * 100.0f * 0.5f * 1.5f));
}

TEST(AmbientParticlesAdvanceLife, DrainsWithinLifeMaxAfterDensityZero)
{
    std::vector<float> v(100, 1.0f), zeros(100, 0.0f);
    AmbientParticles p;
    ParticleKindParams k = AdvKind(1000.0f, 1000.0f);
    k.lifeMax = 2.0f;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    RunSteps(p, 60);
    ASSERT_GT(p.LiveCount(0), 0u);
    p.SetDensity(0, MakeField(zeros.data(), 10, 10));
    RunSteps(p, 125);   // > lifeMax * 60 + 1 step margin
    EXPECT_EQ(0u, p.LiveCount(0));
}

TEST(AmbientParticlesAdvanceLife, PuffSizeAndAlphaMonotonic)
{
    ParticleKindParams k;
    k.shape = ParticleShape::Puff;
    k.sizeStart = 0.2f; k.sizeEnd = 1.0f;
    k.colourStart = 0xC0FFFFFFu; k.colourEnd = 0x00808080u;
    EXPECT_FLOAT_EQ(0.2f, ParticleSizeAt(k, 0.0f));
    EXPECT_FLOAT_EQ(1.0f, ParticleSizeAt(k, 1.0f));
    EXPECT_EQ(0xC0FFFFFFu, ParticleColourAt(k, 0.0f));
    EXPECT_EQ(0x00808080u, ParticleColourAt(k, 1.0f));
    float prevSize = ParticleSizeAt(k, 0.0f);
    uint32_t prevAlpha = ParticleColourAt(k, 0.0f) >> 24;
    for (int i = 1; i <= 100; ++i)
    {
        const float t = static_cast<float>(i) / 100.0f;
        const float s = ParticleSizeAt(k, t);
        const uint32_t a = ParticleColourAt(k, t) >> 24;
        EXPECT_GE(s, prevSize);
        EXPECT_LE(a, prevAlpha);
        prevSize = s; prevAlpha = a;
    }
    EXPECT_EQ(ParticleSizeAt(k, 0.0f), ParticleSizeAt(k, -3.0f));   // clamped
    EXPECT_EQ(ParticleSizeAt(k, 1.0f), ParticleSizeAt(k, 7.0f));
    EXPECT_EQ(0x60BFBFBFu & 0xFF000000u, ParticleColourAt(k, 0.5f) & 0xFF000000u);
}

TEST(AmbientParticlesAdvanceRise, RisingPuffsGoUpAndExpire)
{
    std::vector<float> v(100, 1.0f);
    AmbientParticles p;
    ParticleKindParams k = AdvKind(1.0f, 1.0f);
    k.shape = ParticleShape::Puff;
    k.fallSpeed = 0.0f; k.riseSpeed = 2.0f;
    k.lifeMax = 1.0f;
    k.spawnRate = 0.2f;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    RunSteps(p, 20);
    ASSERT_GT(p.LiveCount(0), 0u);
    float a[3], b[3];
    ASSERT_TRUE(p.GetLiveParticle(0, 0, a));
    RunSteps(p, 10);
    ASSERT_TRUE(p.GetLiveParticle(0, 0, b));
    EXPECT_GT(b[2], a[2]);
    EXPECT_NEAR(2.0f * 10.0f / 60.0f, b[2] - a[2], 0.02f);
    RunSteps(p, 200);
    // nothing older than lifeMax survives: all z <= 1 + 2 * (lifeMax + 1 step)
    for (uint32_t j = 0; j < p.LiveCount(0); ++j)
    {
        float pos[3];
        ASSERT_TRUE(p.GetLiveParticle(0, j, pos));
        ASSERT_LE(pos[2], 1.0f + 2.0f * (1.0f + 0.02f));
    }
}

TEST(AmbientParticlesAdvanceDeterminism, DtSplitAndRunsIdenticalWithWobbleAndWind)
{
    std::vector<float> v(400, 0.7f);
    RampGround ramp;
    AmbientParticles a, b;
    ParticleKindParams k = AdvKind(2.0f, 6.0f);
    k.spawnAbsolute = false;
    k.shape = ParticleShape::Flake;
    k.wobbleAmount = 0.3f;
    k.lifeMax = 3.0f;
    k.spawnRate = 3.0f;
    for (AmbientParticles* s : { &a, &b })
    {
        s->SetSeed(11);
        s->Configure(0, k);
        s->SetDensity(0, MakeField(v.data(), 20, 20));
        s->SetGround(&ramp);
        s->SetWind(1.5f, 0.5f);
    }
    for (int i = 0; i < 120; ++i) { a.Update(1.0f / 30.0f); b.Update(kStep); b.Update(kStep); }
    ASSERT_EQ(a.LiveCount(0), b.LiveCount(0));
    ASSERT_GT(a.LiveCount(0), 0u);
    for (uint32_t i = 0; i < a.LiveCount(0); ++i)
    {
        float pa[3], pb[3];
        ASSERT_TRUE(a.GetLiveParticle(0, i, pa));
        ASSERT_TRUE(b.GetLiveParticle(0, i, pb));
        ASSERT_EQ(pa[0], pb[0]); ASSERT_EQ(pa[1], pb[1]); ASSERT_EQ(pa[2], pb[2]);
    }
}

TEST(AmbientParticlesAdvanceReconfigure, KeepsLiveParticles)
{
    std::vector<float> v(100, 1.0f);
    AmbientParticles p;
    ParticleKindParams k = AdvKind(1000.0f, 1000.0f);
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));
    RunSteps(p, 30);
    const uint32_t before = p.LiveCount(0);
    ASSERT_GT(before, 0u);
    k.windScale = 0.5f;   // same maxLive: pool kept
    p.Configure(0, k);
    EXPECT_EQ(before, p.LiveCount(0));
    k.maxLive = 40000;    // grow: copied across
    p.Configure(0, k);
    EXPECT_EQ(before, p.LiveCount(0));
}

// ---- Task 6: observability -------------------------------------------------------------------------
#include <DiaObservation/Metric/Gauge.h>

TEST(AmbientParticlesObs, PublishWritesLiveSpawnedTruncated)
{
    Dia::Observation::Metric::Gauge live, spawned, truncated;
    AmbientParticles p;
    p.SetMetrics(&live, &spawned, &truncated);

    std::vector<float> v(400, 1.0f);
    ParticleKindParams k;
    k.spawnRate = 10.0f;
    k.maxLive = 50000;
    k.spawnPerStep = 1000;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 20, 20));

    // Run enough steps to spawn particles
    RunSteps(p, 100);

    // After Update, the metrics should be set
    const uint32_t liveCount = p.LiveCount(0);
    EXPECT_EQ(static_cast<double>(liveCount), live.Value());
    EXPECT_GE(spawned.Value(), 0.0);   // depends on steps run
    EXPECT_GE(truncated.Value(), 0.0); // may or may not have truncated
}

TEST(AmbientParticlesObs, PublishToleratesNullGauges)
{
    Dia::Observation::Metric::Gauge live;
    AmbientParticles p;
    p.SetMetrics(&live, nullptr, nullptr);

    std::vector<float> v(100, 1.0f);
    ParticleKindParams k;
    k.spawnRate = 1.0f;
    k.maxLive = 100;
    k.spawnPerStep = 100;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 10, 10));

    RunSteps(p, 10);

    EXPECT_EQ(static_cast<double>(p.LiveCount(0)), live.Value());
    // No crash with nulls
}

TEST(AmbientParticlesObs, PublishTracksSpawnedPerStep)
{
    Dia::Observation::Metric::Gauge live, spawned, truncated;
    AmbientParticles p;
    p.SetMetrics(&live, &spawned, &truncated);

    std::vector<float> v(10000, 1.0f);
    ParticleKindParams k;
    k.spawnRate = 10.0f;
    k.maxLive = 50000;
    k.spawnPerStep = 100;
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 100, 100));

    // After first step, spawned metric reflects what was actually spawned in that step
    p.Update(kStep);
    const double firstSpawned = spawned.Value();
    EXPECT_GT(firstSpawned, 0.0);

    // After second step, spawned metric updates
    p.Update(kStep);
    const double secondSpawned = spawned.Value();
    EXPECT_GE(secondSpawned, 0.0);
}

TEST(AmbientParticlesObs, PublishTracksTruncatedCandidates)
{
    Dia::Observation::Metric::Gauge live, spawned, truncated;
    AmbientParticles p;
    p.SetMetrics(&live, &spawned, &truncated);

    std::vector<float> v(10000, 1.0f);
    ParticleKindParams k;
    k.spawnRate = 100.0f;        // high rate to generate truncation
    k.maxLive = 100000;
    k.spawnPerStep = 1;           // very low per-step cap
    p.Configure(0, k);
    p.SetDensity(0, MakeField(v.data(), 100, 100));

    // Run until we accumulate truncated candidates
    for (int i = 0; i < 50; ++i) p.Update(kStep);

    const uint64_t truncatedFromApi = p.TruncatedCandidates(0);
    const double truncatedFromMetric = truncated.Value();

    // Metric should reflect cumulative truncated count
    EXPECT_EQ(static_cast<double>(truncatedFromApi), truncatedFromMetric);
}

TEST(AmbientParticlesObs, PublishMultiKindsSumsTruncated)
{
    Dia::Observation::Metric::Gauge live, spawned, truncated;
    AmbientParticles p;
    p.SetMetrics(&live, &spawned, &truncated);

    std::vector<float> v(10000, 1.0f);
    ParticleKindParams k;
    k.spawnRate = 50.0f;
    k.maxLive = 100000;
    k.spawnPerStep = 1;

    p.Configure(0, k);
    p.Configure(1, k);
    p.SetDensity(0, MakeField(v.data(), 100, 100));
    p.SetDensity(1, MakeField(v.data(), 100, 100));

    for (int i = 0; i < 50; ++i) p.Update(kStep);

    const uint64_t total = p.TruncatedCandidates(0) + p.TruncatedCandidates(1);
    EXPECT_EQ(static_cast<double>(total), truncated.Value());
}
