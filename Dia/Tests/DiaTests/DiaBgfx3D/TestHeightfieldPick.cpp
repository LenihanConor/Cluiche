// TestHeightfieldPick.cpp - RayHitHeightfield (Feature E task 8): ray vs the displaced surface
// z = -heightScale * HeightAt(x, y), marching plus bisection.

#include <gtest/gtest.h>
#include <DiaBgfx3D/HeightfieldMesh.h>
#include <DiaCamera3D/ViewportTransform3D.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaMaths/Core/Angle.h>
#include <DiaMaths/Vector/Vector2D.h>
#include <DiaMaths/Vector/Vector3D.h>

#include <cmath>
#include <limits>
#include <vector>

using namespace Dia::Bgfx3D;
using Dia::Maths::Vector3D;

namespace
{
    constexpr uint32_t kW = 100;
    constexpr uint32_t kHt = 80;
    constexpr float kTpu = 1.0f;
    constexpr float kScale = 20.0f;

    std::vector<float> Flat(float h) { return std::vector<float>(kW * kHt, h); }

    // Height = slope * x (texel centres at i + 0.5), so HeightAt is exactly slope * x inside the border.
    std::vector<float> Ramp(float slope)
    {
        std::vector<float> v(kW * kHt);
        for (uint32_t j = 0; j < kHt; ++j)
            for (uint32_t i = 0; i < kW; ++i)
                v[j * kW + i] = slope * (static_cast<float>(i) + 0.5f) / kTpu;
        return v;
    }

    HeightfieldRay Ray(float ox, float oy, float oz, float dx, float dy, float dz)
    {
        HeightfieldRay r;
        r.origin = Vector3D(ox, oy, oz);
        r.dir = Vector3D(dx, dy, dz);
        return r;
    }

    const Vector3D kUntouched(-7.0f, -8.0f, -9.0f);

    bool Hit(const HeightfieldRay& r, const std::vector<float>& h, Vector3D& out, float scale = kScale)
    {
        return RayHitHeightfield(r, h.data(), kW, kHt, kTpu, scale, out);
    }
}

TEST(HeightfieldPick, FlatFieldTiltedRayHitsAnalyticPlanePoint)
{
    const auto h = Flat(0.5f);   // surface z = -10
    // From (20, 70, -50) heading (0.3, -0.2, 0.9): z reaches -10 at t = 40 / 0.9.
    const HeightfieldRay r = Ray(20.0f, 70.0f, -50.0f, 0.3f, -0.2f, 0.9f);
    const float t = 40.0f / 0.9f;
    Vector3D hit = kUntouched;
    ASSERT_TRUE(Hit(r, h, hit));
    EXPECT_NEAR(hit.x, 20.0f + 0.3f * t, 1e-3f);
    EXPECT_NEAR(hit.y, 70.0f - 0.2f * t, 1e-3f);
    EXPECT_NEAR(hit.z, -10.0f, 1e-3f);
}

TEST(HeightfieldPick, FlatFieldNonNormalisedDirectionGivesSameHit)
{
    const auto h = Flat(0.5f);
    Vector3D a, b;
    ASSERT_TRUE(Hit(Ray(20.0f, 70.0f, -50.0f, 0.3f, -0.2f, 0.9f), h, a));
    ASSERT_TRUE(Hit(Ray(20.0f, 70.0f, -50.0f, 3.0f, -2.0f, 9.0f), h, b));
    EXPECT_NEAR(a.x, b.x, 1e-3f);
    EXPECT_NEAR(a.y, b.y, 1e-3f);
    EXPECT_NEAR(a.z, b.z, 1e-3f);
}

TEST(HeightfieldPick, RampHitWithinOneGridStepOfAnalytic)
{
    const float slope = 0.01f;          // surface z = -kScale * slope * x = -0.2 x
    const auto h = Ramp(slope);
    // Ray: x = 10 + t, z = -50 + 0.5 t (dir (1, 0, 0.5)); -50 + 0.5 t = -0.2 (10 + t) -> t = 48 / 0.7.
    const float t = 48.0f / 0.7f;
    const float ex = 10.0f + t;
    const float ez = -0.2f * ex;
    Vector3D hit = kUntouched;
    ASSERT_TRUE(Hit(Ray(10.0f, 40.0f, -50.0f, 1.0f, 0.0f, 0.5f), h, hit));
    const float dx = hit.x - ex, dy = hit.y - 40.0f, dz = hit.z - ez;
    EXPECT_LT(std::sqrt(dx * dx + dy * dy + dz * dz), 1.0f / kTpu);
    EXPECT_NEAR(hit.z, -kScale * HeightAt(h.data(), kW, kHt, kTpu, hit.x, hit.y), 1e-3f);   // lies on the surface
}

TEST(HeightfieldPick, MissesLeaveHitUntouched)
{
    const auto h = Flat(0.5f);
    Vector3D hit = kUntouched;
    // Pointing away (up and away).
    EXPECT_FALSE(Hit(Ray(20.0f, 40.0f, -50.0f, 0.0f, 0.0f, -1.0f), h, hit));
    // Beside the field (x < 0, heading further -x while descending).
    EXPECT_FALSE(Hit(Ray(-10.0f, 40.0f, -50.0f, -1.0f, 0.0f, 1.0f), h, hit));
    // Above the field, parallel to it.
    EXPECT_FALSE(Hit(Ray(-20.0f, 40.0f, -50.0f, 1.0f, 0.0f, 0.0f), h, hit));
    // Descending but hits the plane beyond maxDistance.
    EXPECT_FALSE(RayHitHeightfield(Ray(20.0f, 40.0f, -50.0f, 0.0f, 0.0f, 1.0f), h.data(), kW, kHt, kTpu, kScale, hit, 10.0f));
    EXPECT_EQ(hit.x, kUntouched.x);
    EXPECT_EQ(hit.y, kUntouched.y);
    EXPECT_EQ(hit.z, kUntouched.z);
}

TEST(HeightfieldPick, InvalidInputsReturnFalse)
{
    const auto h = Flat(0.5f);
    const HeightfieldRay good = Ray(20.0f, 40.0f, -50.0f, 0.0f, 0.0f, 1.0f);
    Vector3D hit = kUntouched;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(RayHitHeightfield(good, nullptr, kW, kHt, kTpu, kScale, hit));
    EXPECT_FALSE(RayHitHeightfield(good, h.data(), 0, kHt, kTpu, kScale, hit));
    EXPECT_FALSE(RayHitHeightfield(good, h.data(), kW, 0, kTpu, kScale, hit));
    EXPECT_FALSE(RayHitHeightfield(good, h.data(), kW, kHt, 0.0f, kScale, hit));
    EXPECT_FALSE(RayHitHeightfield(good, h.data(), kW, kHt, kTpu, 0.0f, hit));
    EXPECT_FALSE(RayHitHeightfield(good, h.data(), kW, kHt, kTpu, nan, hit));
    EXPECT_FALSE(Hit(Ray(20.0f, 40.0f, -50.0f, 0.0f, 0.0f, 0.0f), h, hit));
    EXPECT_FALSE(Hit(Ray(20.0f, 40.0f, -50.0f, nan, 0.0f, 1.0f), h, hit));
    EXPECT_FALSE(Hit(Ray(nan, 40.0f, -50.0f, 0.0f, 0.0f, 1.0f), h, hit));
    EXPECT_EQ(hit.x, kUntouched.x);
    EXPECT_EQ(hit.z, kUntouched.z);
}

TEST(HeightfieldPick, RayStartingBelowSurfaceReturnsFalse)
{
    const auto h = Flat(0.5f);   // surface z = -10
    Vector3D hit = kUntouched;
    EXPECT_FALSE(Hit(Ray(20.0f, 40.0f, -5.0f, 0.0f, 0.0f, 1.0f), h, hit));    // inside the terrain
    EXPECT_FALSE(Hit(Ray(20.0f, 40.0f, 5.0f, 0.0f, 0.0f, -1.0f), h, hit));    // underground, heading up
    EXPECT_EQ(hit.z, kUntouched.z);
}

TEST(HeightfieldPick, RayEnteringThroughFieldEdgeBelowSurfaceHitsAtEdge)
{
    const auto h = Flat(0.5f);   // surface z = -10, field x in [0, 100]
    Vector3D hit = kUntouched;
    // Level ray at z = -5 (below the surface top) entering from -x: meets the edge wall at x = 0.
    ASSERT_TRUE(Hit(Ray(-30.0f, 40.0f, -5.0f, 1.0f, 0.0f, 0.0f), h, hit));
    EXPECT_NEAR(hit.x, 0.0f, 1e-3f);
    EXPECT_NEAR(hit.y, 40.0f, 1e-3f);
}

TEST(HeightfieldPick, RayLandingExactlyOnFieldEdgeHits)
{
    const auto h = Flat(0.5f);
    Vector3D hit = kUntouched;
    // Straight down along x = 0 and along the far edge x = 100 (HeightAt is 0 at/after the extent; the
    // pick clamps the sample just inside).
    ASSERT_TRUE(Hit(Ray(0.0f, 40.0f, -50.0f, 0.0f, 0.0f, 1.0f), h, hit));
    EXPECT_NEAR(hit.z, -10.0f, 1e-3f);
    hit = kUntouched;
    ASSERT_TRUE(Hit(Ray(100.0f, 40.0f, -50.0f, 0.0f, 0.0f, 1.0f), h, hit));
    EXPECT_NEAR(hit.z, -10.0f, 1e-3f);
}

TEST(HeightfieldPick, BumpOccludesPointBehindIt)
{
    auto h = Flat(0.0f);
    // Peak of height 1 (world z = -20) around x = 50, y = 40, one texel wide plateau of 5x5.
    for (uint32_t j = 38; j < 43; ++j)
        for (uint32_t i = 48; i < 53; ++i)
            h[j * kW + i] = 1.0f;
    Vector3D hit = kUntouched;
    // From x = 10 at z = -40 heading +x and down: reaches z = 0 (flat ground) near x = 90, but the peak
    // top (z = -20) is crossed first near x = 50.
    const HeightfieldRay r = Ray(10.0f, 40.5f, -40.0f, 1.0f, 0.0f, 0.5f);
    ASSERT_TRUE(Hit(r, h, hit));
    EXPECT_GT(hit.x, 40.0f);
    EXPECT_LT(hit.x, 56.0f);
    EXPECT_LT(hit.z, -1.0f);   // on the bump, not the ground
}

TEST(HeightfieldPick, CameraRayRoundTripsThroughWorldToScreen)
{
    const auto h = Flat(0.5f);   // surface z = -10
    Dia::Graphics3D::Camera3D cam;
    cam.SetView(Vector3D(50.0f, 110.0f, -60.0f), Vector3D(50.0f, 50.0f, 0.0f), Vector3D(0.0f, 0.0f, -1.0f));
    cam.SetPerspective(Dia::Maths::Angle::FromDegrees(50.0f), 1.0f, 0.1f, 1000.0f);
    const Dia::Maths::Vector2D window(800.0f, 800.0f);
    Dia::Camera3D::ViewportTransform3D vt(cam.view, cam.projection, window);

    const Dia::Maths::Vector2D pixels[] = { {400.0f, 400.0f}, {400.0f, 300.0f}, {250.0f, 500.0f}, {610.0f, 380.0f} };
    for (const auto& px : pixels)
    {
        HeightfieldRay r;
        vt.ScreenToWorldRay(px, r.origin, r.dir);
        Vector3D hit = kUntouched;
        ASSERT_TRUE(Hit(r, h, hit)) << px.x << "," << px.y;
        EXPECT_NEAR(hit.z, -10.0f, 1e-2f);
        Dia::Maths::Vector2D back;
        ASSERT_TRUE(vt.WorldToScreen(hit, back));
        EXPECT_NEAR(back.x, px.x, 0.5f);
        EXPECT_NEAR(back.y, px.y, 0.5f);
    }
}
