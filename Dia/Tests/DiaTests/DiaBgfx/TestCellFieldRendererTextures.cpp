// TestCellFieldRendererTextures.cpp - device test for the CellField bgfx texture factories, which
// now own their textures as BgfxTextureHandle (CreateDynamic/Update) (DiaBgfx3D Feature A task 9b).
// Read-back: sampled draw into an RGBA8 RenderTarget of the same size (see TestDynamicTexture.cpp).

#include <gtest/gtest.h>
#include <DiaBgfx/Renderers/CellFieldRenderer.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestReadback.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>

#include <cmath>
#include <cstdint>
#include <vector>

using Dia::Bgfx::BgfxCellFieldGpuColourMapFactory;
using Dia::Bgfx::BgfxCellFieldGpuTextureFactory;
using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetDesc;
using Dia::Bgfx::ShaderProgram;

namespace
{
    constexpr bgfx::ViewId kSampleView = 31;

    struct SpriteVertex { float x, y, z, u, v; uint32_t abgr; };

    int Quant(float v) { return static_cast<int>(std::lround(v * 255.0f)); }
}

class DiaBgfx_CellFieldRendererTexturesTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
        mShadersFound = Dia::Bgfx::Testing::IsAvailable();
        if (!mShadersFound)
            return;
        mLoaded = mProgram.LoadFromPath(Dia::Bgfx::Testing::ShaderRoot(), "dx11", "vs_sprite.bin", "fs_sprite.bin");
        mSampler = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);
    }

    void TearDown() override
    {
        if (bgfx::isValid(mSampler))
            bgfx::destroy(mSampler);
        mSampler = BGFX_INVALID_HANDLE;
        mProgram = ShaderProgram();
        mDevice.Shutdown();
    }

    bool RequireShaders()
    {
        EXPECT_TRUE(mShadersFound) << Dia::Bgfx::Testing::MissingMessage();
        if (!mShadersFound)
            return false;
        EXPECT_TRUE(mLoaded) << "Failed to load vs_sprite/fs_sprite from '" << Dia::Bgfx::Testing::ShaderRoot() << "/dx11'";
        return mLoaded;
    }

    // Draws tex full-screen into a fresh tw x th RGBA8 target and reads every pixel back.
    bool Sample(unsigned short texIdx, unsigned tw, unsigned th, std::vector<uint8_t>& out)
    {
        RenderTarget target;
        RenderTargetDesc d;
        d.width = static_cast<uint16_t>(tw);
        d.height = static_cast<uint16_t>(th);
        if (!target.Create(d))
            return false;

        bgfx::VertexLayout layout;
        layout.begin()
            .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
            .end();

        bgfx::FrameBufferHandle fb;
        fb.idx = target.FramebufferIdx();
        bgfx::setViewFrameBuffer(kSampleView, fb);
        bgfx::setViewClear(kSampleView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000FF, 1.0f, 0);

        bgfx::TransientVertexBuffer tvb;
        if (bgfx::getAvailTransientVertexBuffer(6, layout) != 6u)
            return false;
        bgfx::allocTransientVertexBuffer(&tvb, 6, layout);
        SpriteVertex* v = reinterpret_cast<SpriteVertex*>(tvb.data);
        const uint32_t white = 0xFFFFFFFF;
        v[0] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
        v[1] = {  1.f, -1.f, 0.f, 1.f, 1.f, white };
        v[2] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
        v[3] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
        v[4] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
        v[5] = { -1.f,  1.f, 0.f, 0.f, 0.f, white };

        const float ident[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
        bgfx::setViewTransform(kSampleView, ident, ident);
        bgfx::setViewRect(kSampleView, 0, 0, static_cast<uint16_t>(tw), static_cast<uint16_t>(th));

        bgfx::TextureHandle th2;
        th2.idx = texIdx;
        bgfx::setVertexBuffer(0, &tvb);
        bgfx::setTexture(0, mSampler, th2);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        bgfx::submit(kSampleView, bgfx::ProgramHandle{ mProgram.GetProgramHandle() });
        bgfx::frame();

        out.assign(static_cast<size_t>(tw) * th * 4, 0);
        const bool ok = Dia::Bgfx::Testing::ReadRegionRGBA8(target.ColourTextureIdx(),
                            static_cast<uint16_t>(tw), static_cast<uint16_t>(th), out.data());
        bgfx::setViewFrameBuffer(kSampleView, BGFX_INVALID_HANDLE);
        bgfx::frame();
        target.Destroy();
        return ok;
    }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
    ShaderProgram mProgram;
    bgfx::UniformHandle mSampler = BGFX_INVALID_HANDLE;
    bool mShadersFound = false;
    bool mLoaded = false;
};

TEST_F(DiaBgfx_CellFieldRendererTexturesTest, GridTextureHoldsTheValuesItWasGivenAndTheLatestUpdate)
{
    if (!RequireShaders()) return;
    BgfxCellFieldGpuTextureFactory factory;
    Dia::Bgfx::CellFieldGpuTextureHandle h = 0;
    ASSERT_TRUE(factory.Create(4, 4, h));

    float values[16];
    for (int i = 0; i < 16; ++i) values[i] = static_cast<float>(i) / 16.0f;
    factory.Update(h, values, 16);
    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(static_cast<unsigned short>(h), 4, 4, px));
    for (int i = 0; i < 16; ++i)
        EXPECT_NEAR(Quant(values[i]), px[i * 4], 1) << "cell " << i;

    for (int i = 0; i < 16; ++i) values[i] = 1.0f - static_cast<float>(i) / 16.0f;
    factory.Update(h, values, 16);
    ASSERT_TRUE(Sample(static_cast<unsigned short>(h), 4, 4, px));
    for (int i = 0; i < 16; ++i)
        EXPECT_NEAR(Quant(values[i]), px[i * 4], 1) << "after update, cell " << i;

    factory.Destroy(h);
}

TEST_F(DiaBgfx_CellFieldRendererTexturesTest, ColourMapHoldsInitialTexelsAndUpdatedTexels)
{
    if (!RequireShaders()) return;
    BgfxCellFieldGpuColourMapFactory factory;
    Dia::Bgfx::CellFieldGpuColourMapHandle h = 0;
    const uint32_t texels[4] = { 0xFF0000FFu, 0x00FF00FFu, 0x0000FFFFu, 0x10203040u };   // 0xRRGGBBAA
    ASSERT_TRUE(factory.CreateRgba8(4, texels, 4, false, h));

    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(static_cast<unsigned short>(h), 4, 1, px));
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_EQ((texels[i] >> 24) & 0xFF, px[i * 4 + 0]) << "R " << i;
        EXPECT_EQ((texels[i] >> 16) & 0xFF, px[i * 4 + 1]) << "G " << i;
        EXPECT_EQ((texels[i] >> 8) & 0xFF, px[i * 4 + 2]) << "B " << i;
    }

    const uint32_t next[4] = { 0x112233FFu, 0x445566FFu, 0x778899FFu, 0xAABBCCFFu };
    factory.UpdateRgba8(h, next, 4);
    ASSERT_TRUE(Sample(static_cast<unsigned short>(h), 4, 1, px));
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_EQ((next[i] >> 24) & 0xFF, px[i * 4 + 0]) << "updated R " << i;
        EXPECT_EQ((next[i] >> 16) & 0xFF, px[i * 4 + 1]) << "updated G " << i;
        EXPECT_EQ((next[i] >> 8) & 0xFF, px[i * 4 + 2]) << "updated B " << i;
    }

    factory.Destroy(h);
}
