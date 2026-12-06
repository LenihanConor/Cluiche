// TestBgfxObservation.cpp - Observability for RenderTarget, BgfxTextureHandle, and Canvas3D
// Tests: ByteSize calculation, metric counter injection, unsupported-format failures,
// Canvas3D scene target fallback to backbuffer, and log channels.

#include <gtest/gtest.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Resources/BgfxTextureHandle.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaBgfx3D/SceneTargetRouting.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestLogCapture.h>
#include <DiaObservation/Metric/Gauge.h>

using namespace Dia::Bgfx;
using namespace Dia::Bgfx3D;
using namespace Dia::Observation::Metric;

namespace
{
    RenderTargetDesc MakeDesc(uint16_t w, uint16_t h, bool hdr = false)
    {
        RenderTargetDesc d;
        d.width = w;
        d.height = h;
        d.hdrColour = hdr;
        d.sampleDepth = true;
        return d;
    }
}

class DiaBgfx_ObservabilityTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
    }
    void TearDown() override { mDevice.Shutdown(); }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
};

// ============================================================================
// RenderTarget::ByteSize tests
// ============================================================================

TEST_F(DiaBgfx_ObservabilityTest, RenderTargetByteSizeZeroBeforeCreate)
{
    RenderTarget rt;
    EXPECT_EQ(0u, rt.ByteSize());
}

TEST_F(DiaBgfx_ObservabilityTest, RenderTargetByteSizeRGBA8)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(16, 8, false)));  // RGBA8
    // colour: 16*8*4; depth D24S8: 16*8*4
    const uint64_t expected = 16u * 8u * 4u + 16u * 8u * 4u;
    EXPECT_EQ(expected, rt.ByteSize());
    rt.Destroy();
}

TEST_F(DiaBgfx_ObservabilityTest, RenderTargetByteSizeRGBA16F)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(16, 8, true)));  // RGBA16F
    // colour: 16*8*8; depth D24S8: 16*8*4
    const uint64_t expected = 16u * 8u * 8u + 16u * 8u * 4u;
    EXPECT_EQ(expected, rt.ByteSize());
    rt.Destroy();
}

TEST_F(DiaBgfx_ObservabilityTest, RenderTargetByteSizeZeroAfterDestroy)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(32, 32)));
    rt.Destroy();
    EXPECT_EQ(0u, rt.ByteSize());
}

// ============================================================================
// RenderTarget::Create failure logs (audit: confirm existing logs exist)
// ============================================================================

TEST_F(DiaBgfx_ObservabilityTest, RenderTargetCreateLogsOnZeroSize)
{
    Dia::Bgfx::Testing::BgfxLogCapture log;
    RenderTarget rt;
    EXPECT_FALSE(rt.Create(MakeDesc(0, 0)));
    EXPECT_EQ(1u, log.Errors("invalid size 0x0"));
    EXPECT_EQ(0u, rt.ByteSize());
}

TEST_F(DiaBgfx_ObservabilityTest, RenderTargetCreateLogsOnOversizeAndByteSizeZero)
{
    Dia::Bgfx::Testing::BgfxLogCapture log;
    RenderTarget rt;
    EXPECT_FALSE(rt.Create(MakeDesc(5000, 5000)));
    EXPECT_EQ(1u, log.Errors("invalid size 5000x5000"));
    EXPECT_EQ(0u, rt.ByteSize());
}

// ============================================================================
// BgfxTextureHandle::SetUpdateCounter tests
// ============================================================================

TEST_F(DiaBgfx_ObservabilityTest, SetUpdateCounterIncrementOnSuccessfulUpdate)
{
    BgfxTextureHandle tex(Dia::Core::StringCRC("test_tex"));
    ASSERT_TRUE(tex.CreateDynamic(4, 4, TextureFormat::RGBA8));

    uint32_t counter = 0;
    tex.SetUpdateCounter(&counter);

    // Successful update should increment
    uint8_t data[4 * 4 * 4] = { 0 };
    ASSERT_TRUE(tex.Update(0, 0, 4, 4, data, sizeof(data)));
    EXPECT_EQ(1u, counter);

    // Another successful update
    ASSERT_TRUE(tex.Update(0, 0, 2, 2, data, sizeof(data)));
    EXPECT_EQ(2u, counter);
}

TEST_F(DiaBgfx_ObservabilityTest, SetUpdateCounterDoesNotIncrementOnFailedUpdate)
{
    BgfxTextureHandle tex(Dia::Core::StringCRC("test_tex"));
    ASSERT_TRUE(tex.CreateDynamic(4, 4, TextureFormat::RGBA8));

    uint32_t counter = 0;
    tex.SetUpdateCounter(&counter);

    // Failed update (null data)
    uint8_t data[64] = { 0 };
    ASSERT_FALSE(tex.Update(0, 0, 4, 4, nullptr, 0));
    EXPECT_EQ(0u, counter);

    // Failed update (zero area)
    ASSERT_FALSE(tex.Update(0, 0, 0, 0, data, sizeof(data)));
    EXPECT_EQ(0u, counter);

    // Successful update increments counter
    ASSERT_TRUE(tex.Update(0, 0, 4, 4, data, sizeof(data)));
    EXPECT_EQ(1u, counter);
}

TEST_F(DiaBgfx_ObservabilityTest, SetUpdateCounterNullPtrDoesNotCrash)
{
    BgfxTextureHandle tex(Dia::Core::StringCRC("test_tex"));
    ASSERT_TRUE(tex.CreateDynamic(4, 4, TextureFormat::RGBA8));

    tex.SetUpdateCounter(nullptr);  // Should be safe

    uint8_t data[4 * 4 * 4] = { 0 };
    ASSERT_TRUE(tex.Update(0, 0, 4, 4, data, sizeof(data)));  // No crash
}

// ============================================================================
// SceneTargetRouting::EffectiveSceneTarget tests
// ============================================================================

TEST_F(DiaBgfx_ObservabilityTest, EffectiveSceneTargetNullInNullOut)
{
    RenderTarget* result = SceneTargetRouting::EffectiveSceneTarget(nullptr);
    EXPECT_EQ(nullptr, result);
}

TEST_F(DiaBgfx_ObservabilityTest, EffectiveSceneTargetUncreatedTargetReturnsNull)
{
    RenderTarget rt;  // Not created
    RenderTarget* result = SceneTargetRouting::EffectiveSceneTarget(&rt);
    EXPECT_EQ(nullptr, result);
}

TEST_F(DiaBgfx_ObservabilityTest, EffectiveSceneTargetCreatedTargetReturnsPointer)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(32, 32)));
    RenderTarget* result = SceneTargetRouting::EffectiveSceneTarget(&rt);
    EXPECT_EQ(&rt, result);
    rt.Destroy();
}

// ============================================================================
// Canvas3D DynTexUpdateMetric tests
// ============================================================================

TEST_F(DiaBgfx_ObservabilityTest, Canvas3DGetDynTexUpdateCounterInitiallyZero)
{
    Dia::Bgfx3D::Canvas3D canvas;
    uint32_t* counter = canvas.GetDynTexUpdateCounter();
    ASSERT_NE(counter, nullptr);
    EXPECT_EQ(*counter, 0u);
}

TEST_F(DiaBgfx_ObservabilityTest, Canvas3DKeepsUncreatedSceneTargetButRoutesNothing)
{
    Dia::Bgfx3D::Canvas3D canvas;
    Dia::Bgfx::RenderTarget uncreated;
    canvas.SetSceneTarget(&uncreated);
    EXPECT_EQ(canvas.GetSceneTarget(), &uncreated);
    EXPECT_EQ(Dia::Bgfx3D::SceneTargetRouting::EffectiveSceneTarget(canvas.GetSceneTarget()), nullptr);
}

// ============================================================================
// Canvas3D::PublishFrameMetrics (AC 11): the per-frame gauge publication StartFrame performs
// ============================================================================

TEST_F(DiaBgfx_ObservabilityTest, Canvas3DPublishesRenderTargetBytesAndDynTexUpdatesThenResetsTheCounter)
{
    Dia::Bgfx3D::Canvas3D canvas;
    Gauge bytes, updates;
    canvas.SetRenderTargetBytesMetric(&bytes);
    canvas.SetDynTexUpdateMetric(&updates);

    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(16, 8, false)));
    BgfxTextureHandle tex(Dia::Core::StringCRC("metric_tex"));
    ASSERT_TRUE(tex.CreateDynamic(4, 4, TextureFormat::RGBA8));
    tex.SetUpdateCounter(canvas.GetDynTexUpdateCounter());
    uint8_t px[4 * 4 * 4] = {};
    ASSERT_TRUE(tex.Update(0, 0, 4, 4, px, sizeof(px)));
    ASSERT_TRUE(tex.Update(0, 0, 1, 1, px, sizeof(px)));
    ASSERT_TRUE(tex.Update(1, 1, 2, 2, px, sizeof(px)));
    EXPECT_EQ(3u, *canvas.GetDynTexUpdateCounter());

    canvas.PublishFrameMetrics(&rt);
    EXPECT_EQ(static_cast<double>(16u * 8u * 4u + 16u * 8u * 4u), bytes.Value());
    EXPECT_EQ(3.0, updates.Value());
    EXPECT_EQ(0u, *canvas.GetDynTexUpdateCounter());

    // Next frame: no updates, no scene target.
    canvas.PublishFrameMetrics(nullptr);
    EXPECT_EQ(0.0, bytes.Value());
    EXPECT_EQ(0.0, updates.Value());
    rt.Destroy();
}

TEST_F(DiaBgfx_ObservabilityTest, Canvas3DPublishFrameMetricsWithoutGaugesStillResetsTheCounter)
{
    Dia::Bgfx3D::Canvas3D canvas;
    *canvas.GetDynTexUpdateCounter() = 7u;
    canvas.PublishFrameMetrics(nullptr);
    EXPECT_EQ(0u, *canvas.GetDynTexUpdateCounter());
}
