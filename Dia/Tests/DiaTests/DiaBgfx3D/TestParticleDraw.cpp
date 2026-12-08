// TestParticleDraw.cpp - Particles feature task 4, pure CPU parts: the per-kind instance build,
// the 48-byte record layout, the draw state flags and the uniform block. The GPU golden image
// (AC 11) is TestParticleDrawGpu.cpp.

#include <gtest/gtest.h>
#include <cmath>
#include <vector>
#include <DiaBgfx3D/AmbientParticles.h>
#include <DiaBgfx3D/InstanceBuffer.h>

using namespace Dia::Bgfx3D;

namespace
{
    const float kOne[1] = { 1.0f };

    DensityField FullField()
    {
        DensityField f;
        f.values = kOne; f.width = 1; f.height = 1;
        f.originX = 0.0f; f.originY = 0.0f; f.cellW = 10.0f; f.cellH = 10.0f;
        return f;
    }

    // One spawn per step at (almost) any density-1 position.
    ParticleKindParams Params(ParticleShape shape)
    {
        ParticleKindParams p;
        p.shape = shape;
        p.maxLive = 256;
        p.spawnRate = 6.0f;          // 6 * 100 area / 60 steps = 10 per step candidate
        p.spawnPerStep = 1;
        return p;
    }

    void StepSim(AmbientParticles& ap, int steps)
    {
        for (int i = 0; i < steps; ++i) ap.Update(AmbientParticles::kStepSeconds);
    }
}

TEST(ParticleDrawLayout, StrideIsValidForBgfxInstancing)
{
    EXPECT_EQ(48u, sizeof(ParticleInstance));
    EXPECT_EQ(kParticleInstanceStride, static_cast<uint32_t>(sizeof(ParticleInstance)));
    EXPECT_TRUE(IsValidInstanceStride(kParticleInstanceStride));
}

TEST(ParticleDrawState, DepthTestOnNoDepthWriteBlendOn)
{
    const ParticleDrawState s = ParticleLayerState();
    EXPECT_TRUE(s.depthTest);
    EXPECT_FALSE(s.depthWrite);
    EXPECT_TRUE(s.blend);
}

TEST(ParticleDrawBuild, EmptyKindBuildsZeroInstancesAndZeroDraws)
{
    AmbientParticles ap;
    ap.Configure(0, Params(ParticleShape::Puff));
    ParticleInstance out[4];
    EXPECT_EQ(0u, ap.BuildInstances(0, out, 4));
    EXPECT_EQ(0u, BuildInstanceDrawPlan(0, ap.BuildInstances(0, out, 4)).DrawCalls());
    // Unconfigured and out-of-range kinds are empty too.
    EXPECT_EQ(0u, ap.BuildInstances(3, out, 4));
    EXPECT_EQ(0u, ap.BuildInstances(AmbientParticles::kMaxKinds, out, 4));
    EXPECT_EQ(0u, ap.BuildInstances(0, nullptr, 4));
}

TEST(ParticleDrawBuild, OneDrawForALiveKind)
{
    AmbientParticles ap;
    ap.Configure(0, Params(ParticleShape::Puff));
    ap.SetDensity(0, FullField());
    ap.SetSeed(7);
    StepSim(ap, 10);
    ASSERT_GT(ap.LiveCount(0), 0u);
    std::vector<ParticleInstance> out(ap.LiveCount(0));
    const uint32_t n = ap.BuildInstances(0, out.data(), static_cast<uint32_t>(out.size()));
    EXPECT_EQ(ap.LiveCount(0), n);
    const InstanceDrawPlan plan = BuildInstanceDrawPlan(0, n);
    EXPECT_EQ(1u, plan.DrawCalls());
    EXPECT_EQ(n, plan.InstanceCount());
}

TEST(ParticleDrawBuild, CapacityLimitsTheBuild)
{
    AmbientParticles ap;
    ap.Configure(0, Params(ParticleShape::Puff));
    ap.SetDensity(0, FullField());
    ap.SetSeed(7);
    StepSim(ap, 10);
    ASSERT_GT(ap.LiveCount(0), 3u);
    ParticleInstance out[3];
    EXPECT_EQ(3u, ap.BuildInstances(0, out, 3));
}

TEST(ParticleDrawBuild, PositionIsSimXYZMappedToRenderXZY)
{
    AmbientParticles ap;
    ap.Configure(0, Params(ParticleShape::Flake));
    ap.SetDensity(0, FullField());
    ap.SetSeed(3);
    StepSim(ap, 5);
    ASSERT_GT(ap.LiveCount(0), 0u);
    std::vector<ParticleInstance> out(ap.LiveCount(0));
    ap.BuildInstances(0, out.data(), static_cast<uint32_t>(out.size()));
    for (uint32_t i = 0; i < out.size(); ++i)
    {
        float p[3];
        ASSERT_TRUE(ap.GetLiveParticle(0, i, p));
        EXPECT_FLOAT_EQ(p[0], out[i].pos[0]);
        EXPECT_FLOAT_EQ(p[2], out[i].pos[1]);   // sim height becomes render up
        EXPECT_FLOAT_EQ(p[1], out[i].pos[2]);
    }
}

TEST(ParticleDrawBuild, StreakStretchIsStreakLengthAlongVelocity)
{
    ParticleKindParams prm = Params(ParticleShape::Streak);
    prm.streakLength = 0.7f;
    prm.fallSpeed = 9.0f;
    prm.windScale = 1.0f;
    AmbientParticles ap;
    ap.Configure(0, prm);
    ap.SetDensity(0, FullField());
    ap.SetWind(3.0f, 0.0f);
    ap.SetSeed(5);
    StepSim(ap, 5);
    ASSERT_GT(ap.LiveCount(0), 0u);
    std::vector<ParticleInstance> out(ap.LiveCount(0));
    ap.BuildInstances(0, out.data(), static_cast<uint32_t>(out.size()));

    // Sim velocity (3, 0, -9) -> render (3, -9, 0), normalised.
    const float inv = 1.0f / std::sqrt(9.0f + 81.0f);
    for (const ParticleInstance& in : out)
    {
        EXPECT_FLOAT_EQ(0.7f, in.length);
        EXPECT_NEAR(3.0f * inv, in.axis[0], 1e-5f);
        EXPECT_NEAR(-9.0f * inv, in.axis[1], 1e-5f);
        EXPECT_NEAR(0.0f, in.axis[2], 1e-5f);
        const float len = std::sqrt(in.axis[0] * in.axis[0] + in.axis[1] * in.axis[1] + in.axis[2] * in.axis[2]);
        EXPECT_NEAR(1.0f, len, 1e-5f);
    }
}

TEST(ParticleDrawBuild, StreakWithNoVelocityFallsBackToDown)
{
    ParticleKindParams prm = Params(ParticleShape::Streak);
    prm.fallSpeed = 0.0f;
    prm.riseSpeed = 0.0f;
    AmbientParticles ap;
    ap.Configure(0, prm);
    ap.SetDensity(0, FullField());
    ap.SetSeed(5);
    StepSim(ap, 3);
    ASSERT_GT(ap.LiveCount(0), 0u);
    std::vector<ParticleInstance> out(ap.LiveCount(0));
    ap.BuildInstances(0, out.data(), static_cast<uint32_t>(out.size()));
    EXPECT_FLOAT_EQ(0.0f, out[0].axis[0]);
    EXPECT_FLOAT_EQ(-1.0f, out[0].axis[1]);
    EXPECT_FLOAT_EQ(0.0f, out[0].axis[2]);
}

TEST(ParticleDrawBuild, FlakeAndPuffHaveNoStretch)
{
    for (ParticleShape shape : { ParticleShape::Flake, ParticleShape::Puff })
    {
        AmbientParticles ap;
        ap.Configure(0, Params(shape));
        ap.SetDensity(0, FullField());
        ap.SetSeed(5);
        StepSim(ap, 3);
        ASSERT_GT(ap.LiveCount(0), 0u);
        std::vector<ParticleInstance> out(ap.LiveCount(0));
        ap.BuildInstances(0, out.data(), static_cast<uint32_t>(out.size()));
        EXPECT_FLOAT_EQ(0.0f, out[0].length);
        EXPECT_FLOAT_EQ(0.0f, out[0].axis[0]);
        EXPECT_FLOAT_EQ(0.0f, out[0].axis[1]);
        EXPECT_FLOAT_EQ(0.0f, out[0].axis[2]);
    }
}

TEST(ParticleDrawBuild, PuffSizeAndColourFollowAgeAtStartMidAndEnd)
{
    ParticleKindParams prm = Params(ParticleShape::Puff);
    prm.sizeStart = 0.2f;
    prm.sizeEnd = 1.0f;
    prm.colourStart = 0xFF102030;
    prm.colourEnd = 0x00F0E0D0;
    prm.lifeMax = 0.2f;           // 12 steps
    prm.fallSpeed = 0.0f;
    prm.riseSpeed = 0.5f;
    prm.spawnHeight[0] = 2.0f; prm.spawnHeight[1] = 3.0f;
    AmbientParticles ap;
    ap.Configure(0, prm);
    ap.SetDensity(0, FullField());
    ap.SetSeed(9);
    StepSim(ap, 11);                  // oldest has 11 steps of age, youngest 1
    ASSERT_GT(ap.LiveCount(0), 3u);
    std::vector<ParticleInstance> out(ap.LiveCount(0));
    ap.BuildInstances(0, out.data(), static_cast<uint32_t>(out.size()));

    float minT = 2.0f, maxT = -1.0f;
    for (const ParticleInstance& in : out)
    {
        EXPECT_FLOAT_EQ(ParticleSizeAt(prm, in.life01), in.size);
        EXPECT_EQ(ParticleColourAt(prm, in.life01), in.colour);
        minT = in.life01 < minT ? in.life01 : minT;
        maxT = in.life01 > maxT ? in.life01 : maxT;
    }
    EXPECT_NEAR(1.0f / 12.0f, minT, 1e-4f);    // near age 0: close to sizeStart
    EXPECT_NEAR(11.0f / 12.0f, maxT, 1e-4f);   // near the end: close to sizeEnd
    // Mid-life is covered by the in-between particles; the ends differ clearly.
    EXPECT_LT(ParticleSizeAt(prm, minT), ParticleSizeAt(prm, 0.5f));
    EXPECT_LT(ParticleSizeAt(prm, 0.5f), ParticleSizeAt(prm, maxT));
}

TEST(ParticleDrawUniforms, BlockCarriesLookShapeAndBasis)
{
    ParticleLook look;
    look.inkColour = 0x80402010u;   // a=0x80 b=0x40 g=0x20 r=0x10
    look.ringWidth = 0.3f;
    look.softEdge = 0.2f;
    look.puffFalloff = 2.5f;
    look.alpha = 0.75f;
    const float right[3] = { 1, 0, 0 };
    const float up[3] = { 0, 1, 0 };
    const ParticleUniformBlock u = BuildParticleUniforms(look, ParticleShape::Flake, right, up);
    EXPECT_FLOAT_EQ(1.0f, u.camRight[0]);
    EXPECT_FLOAT_EQ(1.0f, u.camUp[1]);
    EXPECT_FLOAT_EQ(1.0f, u.shape[0]);
    EXPECT_FLOAT_EQ(0.3f, u.look[0]);
    EXPECT_FLOAT_EQ(0.2f, u.look[1]);
    EXPECT_FLOAT_EQ(2.5f, u.look[2]);
    EXPECT_FLOAT_EQ(0.75f, u.look[3]);
    EXPECT_NEAR(16.0f / 255.0f, u.ink[0], 1e-6f);
    EXPECT_NEAR(32.0f / 255.0f, u.ink[1], 1e-6f);
    EXPECT_NEAR(64.0f / 255.0f, u.ink[2], 1e-6f);
    EXPECT_NEAR(128.0f / 255.0f, u.ink[3], 1e-6f);
    EXPECT_FLOAT_EQ(0.0f, BuildParticleUniforms(look, ParticleShape::Streak, right, up).shape[0]);
    EXPECT_FLOAT_EQ(2.0f, BuildParticleUniforms(look, ParticleShape::Puff, right, up).shape[0]);
}

TEST(ParticleDrawGpu, BeforeInitGpuDrawsNothing)
{
    AmbientParticles ap;
    EXPECT_FALSE(ap.IsGpuReady());
    EXPECT_EQ(0u, ap.LastDrawCalls());
    EXPECT_EQ(0u, ap.LastInstancesDrawn());
}
