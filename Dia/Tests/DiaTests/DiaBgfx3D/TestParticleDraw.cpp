// TestParticleDraw.cpp - Particles feature task 4, pure CPU parts: the per-kind instance build,
// the 48-byte record layout, the draw state flags and the uniform block. The GPU golden image
// (AC 11) is TestParticleDrawGpu.cpp.

#include <gtest/gtest.h>
#include <cmath>
#include <vector>
#include <DiaBgfx3D/AmbientParticles.h>
#include <DiaBgfx3D/InstanceBuffer.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaMaths/Core/Angle.h>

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

// ---- Task 5: frustum culling (AC 9, AC 10) ----------------------------------------------------
namespace
{
    // Camera at render (0,10,0) looking down -Z, 60 degree vertical fov, aspect 1, near 0.1, far 100.
    // At distance d the half extent of the view is d * tan(30 deg) = 0.577 d.
    Dia::Graphics3D::Camera3D CullCamera()
    {
        Dia::Graphics3D::Camera3D cam;
        cam.SetPerspective(Dia::Maths::Angle::FromDegrees(60.0f), 1.0f, 0.1f, 100.0f);
        cam.SetView(Dia::Maths::Vector3D(0.0f, 10.0f, 0.0f), Dia::Maths::Vector3D(0.0f, 10.0f, -1.0f), Dia::Maths::Vector3D(0.0f, 1.0f, 0.0f));
        return cam;
    }

    ParticleFrustum CullFrustum()
    {
        const Dia::Graphics3D::Camera3D cam = CullCamera();
        return ParticleFrustumFromViewProj(cam.projection * cam.view);
    }

    // A static particle at RENDER position (rx, ry, rz) (sim x = rx, y = rz, z = ry). Needs ry > 0.
    void Place(AmbientParticles& ap, uint32_t kind, float rx, float ry, float rz)
    {
        ap.SetSpawnRect(rx, rz, rx + 0.001f, rz + 0.001f);
        ap.Update(AmbientParticles::kStepSeconds);
        ASSERT_GT(ap.LiveCount(kind), 0u);
        (void)ry;
    }

    ParticleKindParams StaticKind(ParticleShape shape, float size, float height)
    {
        ParticleKindParams p;
        p.shape = shape;
        p.maxLive = 64;
        p.spawnRate = 1.0e9f;        // expected >> 1 even over the 1 mm test rect: always at the cap
        p.spawnPerStep = 1;
        p.spawnHeight[0] = p.spawnHeight[1] = height;
        p.spawnAbsolute = true;
        p.wobbleAmount = 0.0f;
        p.fallSpeed = 0.0f;
        p.riseSpeed = 0.0f;
        p.windScale = 0.0f;
        p.sizeStart = p.sizeEnd = size;
        p.lifeMax = 1000.0f;
        p.streakLength = 0.0f;
        return p;
    }

    const float kBig[1] = { 1.0f };
    DensityField WideField()
    {
        DensityField f;
        f.values = kBig; f.width = 1; f.height = 1;
        f.originX = -1000.0f; f.originY = -1000.0f; f.cellW = 2000.0f; f.cellH = 2000.0f;
        return f;
    }

    // One kind holding one static particle per entry (render positions; all at the kind's height).
    void Fill(AmbientParticles& ap, uint32_t kind, const ParticleKindParams& prm, const float (*pts)[2], int n)
    {
        ap.Configure(kind, prm);
        ap.SetDensity(kind, WideField());
        for (int i = 0; i < n; ++i) Place(ap, kind, pts[i][0], prm.spawnHeight[0], pts[i][1]);
    }

    uint32_t Build(const AmbientParticles& ap, uint32_t kind, const ParticleFrustum* fr)
    {
        std::vector<ParticleInstance> out(64);
        return ap.BuildInstances(kind, out.data(), 64, fr);
    }
}

// Height 10 (render y) puts every particle on the camera's eye level; points are (render x, render z).
TEST(ParticleCull, ParticlesInsideTheFrustumAreAllSubmitted)
{
    const float pts[3][2] = { { 0.0f, -10.0f }, { 2.0f, -20.0f }, { -3.0f, -50.0f } };
    AmbientParticles ap;
    Fill(ap, 0, StaticKind(ParticleShape::Flake, 0.1f, 10.0f), pts, 3);
    ASSERT_EQ(3u, ap.LiveCount(0));
    const ParticleFrustum fr = CullFrustum();
    EXPECT_EQ(3u, Build(ap, 0, &fr));
    EXPECT_EQ(0u, ap.LastCulledCount());
}

TEST(ParticleCull, LeftRightBehindAndBeyondFarAreCulledAndCounted)
{
    // left (-50, -10), right (50, -10), behind (0, +10), beyond far (0, -200)
    const float pts[4][2] = { { -50.0f, -10.0f }, { 50.0f, -10.0f }, { 0.0f, 10.0f }, { 0.0f, -200.0f } };
    AmbientParticles ap;
    Fill(ap, 0, StaticKind(ParticleShape::Flake, 0.1f, 10.0f), pts, 4);
    ASSERT_EQ(4u, ap.LiveCount(0));
    const ParticleFrustum fr = CullFrustum();
    EXPECT_EQ(0u, Build(ap, 0, &fr));
    EXPECT_EQ(4u, ap.LastCulledCount());
}

TEST(ParticleCull, AboveAndBelowTheViewAreCulled)
{
    const ParticleFrustum fr = CullFrustum();
    {
        AmbientParticles ap;   // render y = 60, view top at y = 10 + 5.77
        ap.Configure(0, StaticKind(ParticleShape::Flake, 0.1f, 60.0f));
        ap.SetDensity(0, WideField());
        Place(ap, 0, 0.0f, 60.0f, -10.0f);
        EXPECT_EQ(0u, Build(ap, 0, &fr));
        EXPECT_EQ(1u, ap.LastCulledCount());
    }
    {
        AmbientParticles ap;   // render y = 0.5, view bottom at y = 4.2
        ap.Configure(0, StaticKind(ParticleShape::Flake, 0.1f, 0.5f));
        ap.SetDensity(0, WideField());
        Place(ap, 0, 0.0f, 0.5f, -10.0f);
        EXPECT_EQ(0u, Build(ap, 0, &fr));
        EXPECT_EQ(1u, ap.LastCulledCount());
    }
}

TEST(ParticleCull, SizeKeepsAParticleJustOutsideTheEdge)
{
    // Right edge at distance 10 is x = 5.77; a particle at x = 6.5 is 0.63 outside the plane.
    const float pts[1][2] = { { 6.5f, -10.0f } };
    const ParticleFrustum fr = CullFrustum();
    {
        AmbientParticles ap;
        ap.SetLook([] { ParticleLook l; l.cullMargin = 0.0f; return l; }());
        Fill(ap, 0, StaticKind(ParticleShape::Flake, 0.01f, 10.0f), pts, 1);
        EXPECT_EQ(0u, Build(ap, 0, &fr));
        EXPECT_EQ(1u, ap.LastCulledCount());
    }
    {
        AmbientParticles ap;
        ap.SetLook([] { ParticleLook l; l.cullMargin = 0.0f; return l; }());
        Fill(ap, 0, StaticKind(ParticleShape::Flake, 2.0f, 10.0f), pts, 1);
        EXPECT_EQ(1u, Build(ap, 0, &fr));
        EXPECT_EQ(0u, ap.LastCulledCount());
    }
}

TEST(ParticleCull, StreakLengthExtendsTheReach)
{
    const float pts[1][2] = { { 6.5f, -10.0f } };
    const ParticleFrustum fr = CullFrustum();
    ParticleKindParams prm = StaticKind(ParticleShape::Streak, 0.01f, 10.0f);
    prm.streakLength = 3.0f;
    AmbientParticles ap;
    ap.SetLook([] { ParticleLook l; l.cullMargin = 0.0f; return l; }());
    Fill(ap, 0, prm, pts, 1);
    EXPECT_EQ(1u, Build(ap, 0, &fr));
}

TEST(ParticleCull, CullMarginZeroVersusLargeChangesTheResult)
{
    const float pts[1][2] = { { 6.5f, -10.0f } };
    const ParticleFrustum fr = CullFrustum();
    AmbientParticles ap;
    Fill(ap, 0, StaticKind(ParticleShape::Flake, 0.01f, 10.0f), pts, 1);
    ParticleLook look;
    look.cullMargin = 0.0f;
    ap.SetLook(look);
    EXPECT_EQ(0u, Build(ap, 0, &fr));
    look.cullMargin = 5.0f;
    ap.SetLook(look);
    EXPECT_EQ(1u, Build(ap, 0, &fr));
    EXPECT_EQ(0u, ap.LastCulledCount());
}

TEST(ParticleCull, DefaultCullMarginIsPositive)
{
    EXPECT_GT(ParticleLook().cullMargin, 0.0f);
}

TEST(ParticleCull, MixGivesExactCountsAndCulledPlusSubmittedIsLive)
{
    const float pts[5][2] = { { 0.0f, -10.0f }, { 50.0f, -10.0f }, { 1.0f, -30.0f }, { 0.0f, 10.0f }, { -2.0f, -5.0f } };
    AmbientParticles ap;
    Fill(ap, 0, StaticKind(ParticleShape::Puff, 0.1f, 10.0f), pts, 5);
    const ParticleFrustum fr = CullFrustum();
    const uint32_t built = Build(ap, 0, &fr);
    EXPECT_EQ(3u, built);
    EXPECT_EQ(2u, ap.LastCulledCount());
    EXPECT_EQ(ap.LiveCount(0), built + ap.LastCulledCount());
}

TEST(ParticleCull, AFullyCulledKindGivesZeroInstancesAndZeroDraws)
{
    const float pts[2][2] = { { 50.0f, -10.0f }, { -50.0f, -10.0f } };
    AmbientParticles ap;
    Fill(ap, 0, StaticKind(ParticleShape::Flake, 0.1f, 10.0f), pts, 2);
    ASSERT_EQ(2u, ap.LiveCount(0));
    const ParticleFrustum fr = CullFrustum();
    const uint32_t n = Build(ap, 0, &fr);
    EXPECT_EQ(0u, n);
    EXPECT_EQ(0u, BuildInstanceDrawPlan(0, n).DrawCalls());
    EXPECT_EQ(2u, ap.LastCulledCount());
}

TEST(ParticleCull, NullFrustumDoesNotCullAndResetsTheCounter)
{
    const float pts[2][2] = { { 50.0f, -10.0f }, { 0.0f, -10.0f } };
    AmbientParticles ap;
    Fill(ap, 0, StaticKind(ParticleShape::Flake, 0.1f, 10.0f), pts, 2);
    const ParticleFrustum fr = CullFrustum();
    EXPECT_EQ(1u, Build(ap, 0, &fr));
    EXPECT_EQ(1u, ap.LastCulledCount());
    EXPECT_EQ(2u, Build(ap, 0, nullptr));
    EXPECT_EQ(0u, ap.LastCulledCount());
}

TEST(ParticleCull, CapacityLimitsSubmittedButNotTheCulledCount)
{
    const float pts[4][2] = { { 0.0f, -10.0f }, { 0.5f, -10.0f }, { 1.0f, -10.0f }, { 50.0f, -10.0f } };
    AmbientParticles ap;
    Fill(ap, 0, StaticKind(ParticleShape::Flake, 0.1f, 10.0f), pts, 4);
    const ParticleFrustum fr = CullFrustum();
    ParticleInstance out[2];
    EXPECT_EQ(2u, ap.BuildInstances(0, out, 2, &fr));
    EXPECT_EQ(1u, ap.LastCulledCount());
}

TEST(ParticleCull, IdentityAndNonFiniteMatricesDoNotCrash)
{
    const float pts[1][2] = { { 0.0f, -10.0f } };
    AmbientParticles ap;
    Fill(ap, 0, StaticKind(ParticleShape::Flake, 0.1f, 10.0f), pts, 1);

    Dia::Maths::Matrix44 ident;
    ident.SetIdentity();
    const ParticleFrustum fi = ParticleFrustumFromViewProj(ident);
    EXPECT_EQ(0u, Build(ap, 0, &fi));          // render z = -10 is outside the clip cube; no crash

    Dia::Maths::Matrix44 bad;
    bad.SetIdentity();
    bad.m[0][0] = std::nanf("");
    bad.m[3][3] = INFINITY;
    const ParticleFrustum fb = ParticleFrustumFromViewProj(bad);
    EXPECT_LE(Build(ap, 0, &fb), 1u);          // must not crash; result unspecified but bounded
}

TEST(ParticleCull, UnconfiguredKindBuildsNothingWithAFrustum)
{
    AmbientParticles ap;
    const ParticleFrustum fr = CullFrustum();
    EXPECT_EQ(0u, Build(ap, 2, &fr));
    EXPECT_EQ(0u, ap.LastCulledCount());
}

// ---- Pipeline particle layer (task 9) ----

TEST(ParticlePipelineLayer, ViewsComeFromTheParticlesLayer)
{
    Dia::Bgfx3D::RenderPipeline p;
    const ParticleDrawViews v = MakeParticleDrawViews(p, 640, 480);
    EXPECT_EQ(p.ViewIdForLayer(Dia::Core::StringCRC("particles")), v.view);
    EXPECT_NE(kParticleViewSkip, v.view);
    EXPECT_NE(p.ViewIdForLayer(Dia::Core::StringCRC("translucent")), v.view);
    EXPECT_NE(p.ViewIdForLayer(Dia::Core::StringCRC("opaque")), v.view);
    EXPECT_EQ(640u, v.width);
    EXPECT_EQ(480u, v.height);
}

TEST(ParticlePipelineLayer, ViewFollowsLayerWhenReordered)
{
    Dia::Bgfx3D::RenderPipeline p;
    const uint16_t before = MakeParticleDrawViews(p, 0, 0).view;
    ASSERT_TRUE(p.SwapLayers(Dia::Core::StringCRC("particles"), Dia::Core::StringCRC("translucent")));
    EXPECT_EQ(before, MakeParticleDrawViews(p, 0, 0).view);   // the view id stays with its layer
}
