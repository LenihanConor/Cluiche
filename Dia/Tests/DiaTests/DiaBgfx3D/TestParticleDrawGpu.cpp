// TestParticleDrawGpu.cpp - Particles AC 11 "no point sprites": one streak, one flake and one puff are
// drawn on the headless D3D11 device into a RenderTarget and read back. Structural checks, not a
// byte-exact golden: the particle is there, a flake has an ink ring, a streak is elongated along its
// axis, a puff's alpha falls off radially. The fixture skips when there is no device (the report
// must say so); a missing cooked shader FAILS (run `dia pipeline` for the test target first).

#include <gtest/gtest.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestReadback.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>
#include <DiaBgfx3D/AmbientParticles.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaMaths/Core/Angle.h>
#include <DiaMaths/Vector/Vector3D.h>

#include <cmath>
#include <vector>

using namespace Dia::Bgfx3D;
using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetDesc;
using Dia::Bgfx::Testing::ReadRegionRGBA8;

namespace
{
    constexpr uint16_t kSize = 64;
    constexpr bgfx::ViewId kView = 30;
    constexpr uint8_t kBackground = 128;      // clear colour, grey
    constexpr float kPixelsPerUnit = 16.0f;   // ortho -2..2 over 64 px

    class ParticleDrawGpuTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            if (!mDevice.Init())
                GTEST_SKIP() << "NO GPU DEVICE: " << mDevice.FailureReason() << " - particle golden-image tests did not run";
            mShadersFound = Dia::Bgfx::Testing::IsAvailable();
            if (!mShadersFound) return;
            mGpuOk = mParticles.InitGpu(Dia::Bgfx::Testing::ShaderRoot(), "dx11");

            RenderTargetDesc d;
            d.width = kSize; d.height = kSize;
            mTargetOk = mTarget.Create(d);

            // DiaMaths ortho maps depth to GL [-1,1] but D3D11 clips to [0,1]: a symmetric range puts the particle plane
            // (5 units from the eye) at ndc depth 0.33, inside both.
            mCamera.SetOrthographic(-2.0f, 2.0f, -2.0f, 2.0f, -15.0f, 15.0f);
            mCamera.SetView(Dia::Maths::Vector3D(0.0f, 0.0f, 5.0f), Dia::Maths::Vector3D(0.0f, 0.0f, 0.0f), Dia::Maths::Vector3D(0.0f, 1.0f, 0.0f));
        }

        void TearDown() override
        {
            mParticles.Shutdown();
            mTarget.Destroy();
            mDevice.Shutdown();
        }

        bool Require()
        {
            EXPECT_TRUE(mShadersFound) << Dia::Bgfx::Testing::MissingMessage();
            if (!mShadersFound) return false;
            EXPECT_TRUE(mGpuOk) << "Could not load 3d/vs_particle.bin + fs_particle.bin from '" << Dia::Bgfx::Testing::ShaderRoot()
                                << "/dx11' (cook shaders: dia pipeline --target googletest)";
            EXPECT_TRUE(mTargetOk);
            return mGpuOk && mTargetOk;
        }

        // Draws the instances as one draw of `shape` and reads the whole target (row 0 = top).
        bool Render(ParticleShape shape, const ParticleInstance* inst, uint32_t count, std::vector<uint8_t>& px)
        {
            bgfx::FrameBufferHandle fb;
            fb.idx = mTarget.FramebufferIdx();
            bgfx::setViewFrameBuffer(kView, fb);
            bgfx::setViewClear(kView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x808080FF, 1.0f, 0);
            bgfx::setViewRect(kView, 0, 0, kSize, kSize);
            bgfx::touch(kView);

            ParticleDrawViews views;
            views.view = kView; views.width = kSize; views.height = kSize;
            const bool ok = mParticles.SubmitInstances(views, mCamera, shape, 0, inst, count);
            bgfx::frame();
            mParticles.EndFrame();
            px.assign(static_cast<size_t>(kSize) * kSize * 4, 0);
            const bool read = ReadRegionRGBA8(mTarget.ColourTextureIdx(), kSize, kSize, px.data());
            bgfx::setViewFrameBuffer(kView, BGFX_INVALID_HANDLE);
            bgfx::frame();
            return ok && read;
        }

        static const uint8_t* At(const std::vector<uint8_t>& px, int x, int y) { return &px[(static_cast<size_t>(y) * kSize + x) * 4]; }
        static bool IsBackground(const uint8_t* p) { return std::abs(int(p[0]) - kBackground) <= 2 && std::abs(int(p[1]) - kBackground) <= 2 && std::abs(int(p[2]) - kBackground) <= 2; }

        static ParticleInstance Make(float size, uint32_t colour)
        {
            ParticleInstance i = {};
            i.size = size;
            i.colour = colour;
            return i;
        }

        Dia::Bgfx::Testing::BgfxTestDevice mDevice;
        AmbientParticles mParticles;
        RenderTarget mTarget;
        Dia::Graphics3D::Camera3D mCamera;
        bool mShadersFound = false, mGpuOk = false, mTargetOk = false;
    };
}

TEST_F(ParticleDrawGpuTest, FlakeIsADiscWithAnInkRing)
{
    if (!Require()) return;
    ParticleLook look;
    look.inkColour = 0xFF000000;   // black ring
    mParticles.SetLook(look);
    ParticleInstance f = Make(2.0f, 0xFF0000FF);   // red, radius 1 world = 16 px
    std::vector<uint8_t> px;
    ASSERT_TRUE(Render(ParticleShape::Flake, &f, 1, px));

    const uint8_t* centre = At(px, 32, 32);
    EXPECT_GT(centre[0], 200);   // red
    EXPECT_LT(centre[1], 60);
    EXPECT_LT(centre[2], 60);

    const uint8_t* ring = At(px, 32 + 14, 32);   // r ~ 0.9
    EXPECT_LT(ring[0], 90) << "ring should be ink-dark";
    EXPECT_NE(centre[0], ring[0]);

    EXPECT_TRUE(IsBackground(At(px, 32 + 20, 32))) << "outside the disc is the background";
    EXPECT_TRUE(IsBackground(At(px, 32, 32 - 20)));
}

TEST_F(ParticleDrawGpuTest, StreakIsElongatedAlongItsAxis)
{
    if (!Require()) return;
    ParticleInstance s = Make(0.4f, 0xFFFFFFFF);
    s.axis[0] = 1.0f;       // long axis along render x
    s.length = 3.0f;        // 48 px long, 6 px wide
    std::vector<uint8_t> px;
    ASSERT_TRUE(Render(ParticleShape::Streak, &s, 1, px));

    int minX = kSize, maxX = -1, minY = kSize, maxY = -1;
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x)
            if (!IsBackground(At(px, x, y)))
            {
                minX = x < minX ? x : minX; maxX = x > maxX ? x : maxX;
                minY = y < minY ? y : minY; maxY = y > maxY ? y : maxY;
            }
    ASSERT_GE(maxX, minX) << "the streak drew nothing";
    const int w = maxX - minX + 1, h = maxY - minY + 1;
    EXPECT_GT(w, 2 * h) << "streak " << w << " x " << h << " px is not elongated along x";
    EXPECT_GT(At(px, 32, 32)[0], 200);                       // body is the particle colour
    EXPECT_GT(At(px, 32 + 19, 32)[0], 200);                  // reaches along the axis
    EXPECT_TRUE(IsBackground(At(px, 32, 32 + 12)));          // not across it
}

TEST_F(ParticleDrawGpuTest, PuffAlphaFallsOffRadially)
{
    if (!Require()) return;
    ParticleInstance p = Make(3.0f, 0xFFFFFFFF);   // white on grey: brighter = more opaque; radius 24 px
    std::vector<uint8_t> px;
    ASSERT_TRUE(Render(ParticleShape::Puff, &p, 1, px));

    const int centre = At(px, 32, 32)[0];
    const int r04 = At(px, 32 + 10, 32)[0];    // r ~ 0.4
    const int r08 = At(px, 32 + 19, 32)[0];    // r ~ 0.8
    const int out = At(px, 32 + 28, 32)[0];    // outside
    EXPECT_GT(centre, 240);
    EXPECT_GT(centre, r04);
    EXPECT_GT(r04, r08);
    EXPECT_GT(r08, out);
    EXPECT_NEAR(kBackground, out, 2);
}

TEST_F(ParticleDrawGpuTest, DrawsAllThreeShapesInOneFramePerKind)
{
    if (!Require()) return;
    // Draw() end to end: three kinds, one per shape, one draw each; an empty fourth kind draws nothing.
    const float one[1] = { 1.0f };
    DensityField f;
    f.values = one; f.width = 1; f.height = 1; f.cellW = 2.0f; f.cellH = 2.0f; f.originX = -1.0f; f.originY = -1.0f;
    const ParticleShape shapes[3] = { ParticleShape::Streak, ParticleShape::Flake, ParticleShape::Puff };
    for (uint32_t k = 0; k < 3; ++k)
    {
        ParticleKindParams prm;
        prm.shape = shapes[k];
        prm.spawnRate = 20.0f; prm.spawnPerStep = 4;
        prm.spawnHeight[0] = 0.5f; prm.spawnHeight[1] = 0.5f;
        prm.spawnAbsolute = true;
        prm.fallSpeed = 0.0f; prm.riseSpeed = 0.0f;
        prm.lifeMax = 5.0f;
        mParticles.Configure(k, prm);
        mParticles.SetDensity(k, f);
    }
    ParticleKindParams empty;
    mParticles.Configure(3, empty);
    mParticles.SetSeed(11);
    for (int i = 0; i < 4; ++i) mParticles.Update(AmbientParticles::kStepSeconds);
    ASSERT_GT(mParticles.LiveCount(0), 0u);

    bgfx::FrameBufferHandle fb;
    fb.idx = mTarget.FramebufferIdx();
    bgfx::setViewFrameBuffer(kView, fb);
    bgfx::setViewClear(kView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x808080FF, 1.0f, 0);
    bgfx::touch(kView);
    ParticleDrawViews views;
    views.view = kView; views.width = kSize; views.height = kSize;
    mParticles.Draw(views, mCamera, 0.0f);
    EXPECT_EQ(3u, mParticles.LastDrawCalls());
    EXPECT_EQ(mParticles.LiveCount(0) + mParticles.LiveCount(1) + mParticles.LiveCount(2), mParticles.LastInstancesDrawn());
    bgfx::frame();
    bgfx::setViewFrameBuffer(kView, BGFX_INVALID_HANDLE);
    bgfx::frame();
}
