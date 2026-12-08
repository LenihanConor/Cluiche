// TestAmbientParticlesMultiKind.cpp - Particles feature task 8: several kinds in one system.
// Kinds sharing a shape stay independent, the kMaxKinds bound, determinism with many kinds,
// one draw per live kind, and reconfiguring one kind leaving the others alone.

#include <gtest/gtest.h>
#include <vector>
#include <DiaBgfx3D/AmbientParticles.h>
#include <DiaBgfx3D/InstanceBuffer.h>

using namespace Dia::Bgfx3D;

namespace
{
    const float kOne[1] = { 1.0f };

    // Cell covering [x0, x0+w) x [0, 10) at density 1.
    DensityField FieldAt(float x0, float w)
    {
        DensityField f;
        f.values = kOne; f.width = 1; f.height = 1;
        f.originX = x0; f.originY = 0.0f; f.cellW = w; f.cellH = 10.0f;
        return f;
    }

    ParticleKindParams Params(ParticleShape shape, uint32_t maxLive, uint32_t perStep, float rate = 6.0f)
    {
        ParticleKindParams p;
        p.shape = shape;
        p.maxLive = maxLive;
        p.spawnRate = rate;
        p.spawnPerStep = perStep;
        p.fallSpeed = 0.5f;      // slow fall so particles stay alive over the test
        p.lifeMax = 60.0f;
        p.spawnHeight[0] = 5.0f; p.spawnHeight[1] = 6.0f;
        return p;
    }

    void StepSim(AmbientParticles& ap, int steps)
    {
        for (int i = 0; i < steps; ++i) ap.Update(AmbientParticles::kStepSeconds);
    }

    uint32_t DrawCallsFor(const AmbientParticles& ap)
    {
        uint32_t calls = 0;
        std::vector<ParticleInstance> out(256);
        for (uint32_t k = 0; k < AmbientParticles::kMaxKinds; ++k)
        {
            const uint32_t n = ap.BuildInstances(k, out.data(), static_cast<uint32_t>(out.size()));
            calls += BuildInstanceDrawPlan(0, n).DrawCalls();
        }
        return calls;
    }
}

TEST(AmbientParticlesMultiKind, SharedShapeKindsKeepIndependentBudgets)
{
    AmbientParticles ap;
    ap.SetSeed(11);
    ap.Configure(0, Params(ParticleShape::Streak, 20, 3));    // rain
    ap.Configure(1, Params(ParticleShape::Streak, 7, 1));     // hail
    ap.SetDensity(0, FieldAt(0.0f, 10.0f));
    ap.SetDensity(1, FieldAt(0.0f, 10.0f));
    uint32_t prev0 = 0, prev1 = 0;
    for (int i = 0; i < 120; ++i)
    {
        StepSim(ap, 1);
        EXPECT_LE(ap.LiveCount(0), 20u);
        EXPECT_LE(ap.LiveCount(1), 7u);
        EXPECT_LE(ap.LiveCount(0) - (ap.LiveCount(0) < prev0 ? ap.LiveCount(0) : prev0), 3u);   // per-step cap, kind 0
        EXPECT_LE(ap.LiveCount(1) - (ap.LiveCount(1) < prev1 ? ap.LiveCount(1) : prev1), 1u);   // per-step cap, kind 1
        prev0 = ap.LiveCount(0); prev1 = ap.LiveCount(1);
    }
    EXPECT_EQ(20u, ap.LiveCount(0));
    EXPECT_EQ(7u, ap.LiveCount(1));
    EXPECT_GT(ap.TruncatedCandidates(0), 0u);
    EXPECT_GT(ap.TruncatedCandidates(1), 0u);
}

TEST(AmbientParticlesMultiKind, DensityFieldsDoNotLeakBetweenKinds)
{
    AmbientParticles ap;
    ap.SetSeed(5);
    ap.Configure(0, Params(ParticleShape::Streak, 200, 5));
    ap.Configure(1, Params(ParticleShape::Streak, 200, 5));
    ap.SetDensity(0, FieldAt(0.0f, 5.0f));    // x in [0,5)
    ap.SetDensity(1, FieldAt(5.0f, 5.0f));    // x in [5,10)
    ap.SetSpawnRect(0.0f, 0.0f, 10.0f, 10.0f);
    StepSim(ap, 60);
    ASSERT_GT(ap.LiveCount(0), 0u);
    ASSERT_GT(ap.LiveCount(1), 0u);
    for (uint32_t i = 0; i < ap.LiveCount(0); ++i)
    {
        float p[3];
        ASSERT_TRUE(ap.GetLiveParticle(0, i, p));
        EXPECT_LT(p[0], 5.0f);
    }
    for (uint32_t i = 0; i < ap.LiveCount(1); ++i)
    {
        float p[3];
        ASSERT_TRUE(ap.GetLiveParticle(1, i, p));
        EXPECT_GE(p[0], 5.0f);
    }
}

TEST(AmbientParticlesMultiKind, KindWithoutDensitySpawnsNothingWhileOthersDo)
{
    AmbientParticles ap;
    ap.SetSeed(9);
    ap.Configure(0, Params(ParticleShape::Flake, 100, 5));
    ap.Configure(1, Params(ParticleShape::Flake, 100, 5));
    ap.SetDensity(0, FieldAt(0.0f, 10.0f));
    StepSim(ap, 30);
    EXPECT_GT(ap.LiveCount(0), 0u);
    EXPECT_EQ(0u, ap.LiveCount(1));
}

TEST(AmbientParticlesMultiKind, LastKindIdWorksAndNextIsRejected)
{
    constexpr uint32_t kLast = AmbientParticles::kMaxKinds - 1;
    AmbientParticles ap;
    ap.SetSeed(2);
    ap.Configure(kLast, Params(ParticleShape::Puff, 50, 5));
    ap.SetDensity(kLast, FieldAt(0.0f, 10.0f));
    // Out-of-range calls must not touch the last valid kind.
    ap.Configure(AmbientParticles::kMaxKinds, Params(ParticleShape::Streak, 1, 1));
    ap.SetDensity(AmbientParticles::kMaxKinds, FieldAt(0.0f, 10.0f));
    StepSim(ap, 30);
    EXPECT_TRUE(ap.IsConfigured(kLast));
    EXPECT_FALSE(ap.IsConfigured(AmbientParticles::kMaxKinds));
    EXPECT_GT(ap.LiveCount(kLast), 0u);
    EXPECT_LE(ap.LiveCount(kLast), 50u);
    EXPECT_EQ(0u, ap.LiveCount(AmbientParticles::kMaxKinds));
    float p[3];
    EXPECT_FALSE(ap.GetLiveParticle(AmbientParticles::kMaxKinds, 0, p));
    EXPECT_EQ(0u, ap.TruncatedCandidates(AmbientParticles::kMaxKinds));
    ParticleInstance out[4];
    EXPECT_EQ(0u, ap.BuildInstances(AmbientParticles::kMaxKinds, out, 4));
    EXPECT_GT(ap.BuildInstances(kLast, out, 4), 0u);
}

TEST(AmbientParticlesMultiKind, AllKindsConfiguredStayWithinTheirBudgets)
{
    AmbientParticles ap;
    ap.SetSeed(21);
    for (uint32_t k = 0; k < AmbientParticles::kMaxKinds; ++k)
    {
        ap.Configure(k, Params(static_cast<ParticleShape>(k % 3), 5 + k, 2));
        ap.SetDensity(k, FieldAt(0.0f, 10.0f));
    }
    StepSim(ap, 90);
    for (uint32_t k = 0; k < AmbientParticles::kMaxKinds; ++k)
        EXPECT_EQ(5u + k, ap.LiveCount(k)) << "kind " << k;
}

TEST(AmbientParticlesMultiKind, DeterministicWithSeveralKinds)
{
    AmbientParticles a, b;
    for (AmbientParticles* ap : { &a, &b })
    {
        ap->SetSeed(777);
        ap->SetWind(0.3f, -0.2f);
        ap->Configure(0, Params(ParticleShape::Streak, 60, 4));
        ap->Configure(1, Params(ParticleShape::Streak, 30, 2, 3.0f));
        ap->Configure(4, Params(ParticleShape::Flake, 40, 3));
        ap->SetDensity(0, FieldAt(0.0f, 10.0f));
        ap->SetDensity(1, FieldAt(2.0f, 6.0f));
        ap->SetDensity(4, FieldAt(0.0f, 10.0f));
    }
    // a: one 1/30 update per pair; b: two 1/60 updates.
    for (int i = 0; i < 40; ++i)
    {
        a.Update(1.0f / 30.0f);
        b.Update(AmbientParticles::kStepSeconds);
        b.Update(AmbientParticles::kStepSeconds);
    }
    EXPECT_EQ(a.StepCount(), b.StepCount());
    EXPECT_EQ(a.RngState(), b.RngState());
    for (uint32_t k = 0; k < AmbientParticles::kMaxKinds; ++k)
    {
        ASSERT_EQ(a.LiveCount(k), b.LiveCount(k)) << "kind " << k;
        for (uint32_t i = 0; i < a.LiveCount(k); ++i)
        {
            float pa[3], pb[3];
            ASSERT_TRUE(a.GetLiveParticle(k, i, pa));
            ASSERT_TRUE(b.GetLiveParticle(k, i, pb));
            EXPECT_EQ(pa[0], pb[0]);
            EXPECT_EQ(pa[1], pb[1]);
            EXPECT_EQ(pa[2], pb[2]);
        }
    }
    EXPECT_GT(a.LiveCount(0) + a.LiveCount(1) + a.LiveCount(4), 0u);
}

TEST(AmbientParticlesMultiKind, DrawCallsEqualKindsWithLiveParticles)
{
    AmbientParticles ap;
    ap.SetSeed(4);
    ap.Configure(0, Params(ParticleShape::Streak, 100, 3));
    ap.Configure(1, Params(ParticleShape::Streak, 100, 3));   // shares a shape, still its own draw
    ap.Configure(2, Params(ParticleShape::Puff, 100, 3));     // configured, no density: empty
    ap.Configure(5, Params(ParticleShape::Flake, 100, 3));
    ap.SetDensity(0, FieldAt(0.0f, 10.0f));
    ap.SetDensity(1, FieldAt(0.0f, 10.0f));
    ap.SetDensity(5, FieldAt(0.0f, 10.0f));
    EXPECT_EQ(0u, DrawCallsFor(ap));
    StepSim(ap, 30);
    ASSERT_GT(ap.LiveCount(0), 0u);
    ASSERT_GT(ap.LiveCount(1), 0u);
    ASSERT_GT(ap.LiveCount(5), 0u);
    ASSERT_EQ(0u, ap.LiveCount(2));
    EXPECT_EQ(3u, DrawCallsFor(ap));
}

TEST(AmbientParticlesMultiKind, ReconfigureOneKindKeepsOthersLive)
{
    AmbientParticles ap;
    ap.SetSeed(8);
    ap.Configure(0, Params(ParticleShape::Streak, 80, 4));
    ap.Configure(1, Params(ParticleShape::Streak, 80, 4));
    ap.SetDensity(0, FieldAt(0.0f, 10.0f));
    ap.SetDensity(1, FieldAt(0.0f, 10.0f));
    StepSim(ap, 40);
    const uint32_t live0 = ap.LiveCount(0);
    const uint32_t live1 = ap.LiveCount(1);
    ASSERT_GT(live0, 5u);
    ASSERT_GT(live1, 5u);
    float before1[3];
    ASSERT_TRUE(ap.GetLiveParticle(1, 0, before1));

    // Grow kind 0 (pool reallocation) and shrink-free change of its params: kind 1 untouched.
    ap.Configure(0, Params(ParticleShape::Streak, 160, 4));
    EXPECT_EQ(live0, ap.LiveCount(0));
    EXPECT_EQ(live1, ap.LiveCount(1));
    float after1[3];
    ASSERT_TRUE(ap.GetLiveParticle(1, 0, after1));
    EXPECT_EQ(before1[0], after1[0]);
    EXPECT_EQ(before1[1], after1[1]);
    EXPECT_EQ(before1[2], after1[2]);

    // Shrink kind 0 below its live count: truncated to the new maxLive, kind 1 still untouched.
    ap.Configure(0, Params(ParticleShape::Streak, 3, 4));
    EXPECT_EQ(3u, ap.LiveCount(0));
    EXPECT_EQ(live1, ap.LiveCount(1));
}
