// TestDynTexUpdateCounterWiring.cpp - the dynamic-texture update counter (bgfx.dyn_tex_updates_per_frame)
// reaches the real texture owners: the CellField GPU factories, CellFieldRenderer and the UI overlay,
// handed down by Canvas3D through the base Canvas.
//
// GPU-free: Canvas/Canvas3D hand-down (the renderers only exist after the first StartFrame, which needs a
// window, so the canvas test checks the plumbing target) and the UIOverlayRenderer setter (no texture exists
// until Composite, which needs a valid UI shader program; the lazy-create path is therefore not exercised).
// Device (BgfxTestDevice): the real CellField factories and a CellFieldRenderer with a null program.

#include <gtest/gtest.h>
#include <DiaBgfx/Canvas.h>
#include <DiaBgfx/Renderers/CellFieldRenderer.h>
#include <DiaBgfx/Renderers/UIOverlayRenderer.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaGraphics/CellField/CellFieldRegistry.h>
#include <DiaGraphics/Frame/CellFieldFrameData.h>
#include "../DiaGraphics/HexTopologyToCellGridDesc.h"

#include <cstdint>
#include <vector>

using namespace Dia::Bgfx;
using namespace Dia::Graphics;

class DiaBgfx_DynTexCounterWiringTest : public ::testing::Test
{
protected:
    // GPU-free tests run without a device; device tests call RequireDevice().
    bool RequireDevice()
    {
        mInited = mDevice.Init();
        return mInited;
    }
    void TearDown() override { if (mInited) mDevice.Shutdown(); }
    bool mInited = false;

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
};

// ---- GPU-free ---------------------------------------------------------------

TEST_F(DiaBgfx_DynTexCounterWiringTest, PlainCanvasHasNoCounter)
{
    Canvas canvas;
    EXPECT_EQ(nullptr, canvas.GetDynTexUpdateCounterTarget());
}

TEST_F(DiaBgfx_DynTexCounterWiringTest, CanvasStoresTheCounterItIsGiven)
{
    Canvas canvas;
    uint32_t counter = 0;
    canvas.SetDynTexUpdateCounter(&counter);
    EXPECT_EQ(&counter, canvas.GetDynTexUpdateCounterTarget());
    canvas.SetDynTexUpdateCounter(nullptr);
    EXPECT_EQ(nullptr, canvas.GetDynTexUpdateCounterTarget());
}

TEST_F(DiaBgfx_DynTexCounterWiringTest, Canvas3DHandsItsOwnCounterToTheBaseCanvas)
{
    Dia::Bgfx3D::Canvas3D canvas;
    ASSERT_NE(nullptr, canvas.GetDynTexUpdateCounter());
    EXPECT_EQ(canvas.GetDynTexUpdateCounter(), canvas.GetDynTexUpdateCounterTarget());
}

TEST_F(DiaBgfx_DynTexCounterWiringTest, UIOverlayRendererKeepsTheCounterBeforeAndAfterTextureCreation)
{
    // Needs a device: OnCanvasSizeChanged creates the dynamic overlay texture. The Composite path (the actual
    // Update) needs a valid UI shader program and is not exercised here.
    if (!RequireDevice()) GTEST_SKIP() << mDevice.FailureReason();
    uint32_t counter = 0;
    UIOverlayRenderer overlay(6, nullptr);
    EXPECT_EQ(nullptr, overlay.GetDynTexUpdateCounter());
    overlay.SetDynTexUpdateCounter(&counter);
    EXPECT_EQ(&counter, overlay.GetDynTexUpdateCounter());
    overlay.OnCanvasSizeChanged(Dia::Maths::Vector2D(8.0f, 8.0f));   // creates the texture with the counter attached
    EXPECT_EQ(&counter, overlay.GetDynTexUpdateCounter());
    EXPECT_EQ(0u, counter);   // creation is not an Update
}

// ---- Device -----------------------------------------------------------------

TEST_F(DiaBgfx_DynTexCounterWiringTest, GridFactoryCountsEachSuccessfulUpdateOnly)
{
    if (!RequireDevice()) GTEST_SKIP() << mDevice.FailureReason();
    BgfxCellFieldGpuTextureFactory factory;
    uint32_t counter = 0;
    factory.SetUpdateCounter(&counter);
    CellFieldGpuTextureHandle h = 0;
    ASSERT_TRUE(factory.Create(4, 4, h));
    EXPECT_EQ(0u, counter);

    std::vector<float> values(16, 0.5f);
    factory.Update(h, values.data(), 16);
    EXPECT_EQ(1u, counter);
    factory.Update(h, values.data(), 16);
    EXPECT_EQ(2u, counter);

    factory.Update(h, values.data(), 15);                   // wrong count: rejected
    factory.Update(h + 1000u, values.data(), 16);           // unknown handle: rejected
    EXPECT_EQ(2u, counter);
    factory.Destroy(h);
}

TEST_F(DiaBgfx_DynTexCounterWiringTest, GridFactoryCounterSetAfterCreateReachesExistingTexture)
{
    if (!RequireDevice()) GTEST_SKIP() << mDevice.FailureReason();
    BgfxCellFieldGpuTextureFactory factory;
    CellFieldGpuTextureHandle h = 0;
    ASSERT_TRUE(factory.Create(2, 2, h));
    std::vector<float> values(4, 1.0f);
    factory.Update(h, values.data(), 4);   // no counter yet: nothing to count into

    uint32_t counter = 0;
    factory.SetUpdateCounter(&counter);
    factory.Update(h, values.data(), 4);
    EXPECT_EQ(1u, counter);

    factory.SetUpdateCounter(nullptr);
    factory.Update(h, values.data(), 4);
    EXPECT_EQ(1u, counter);
    factory.Destroy(h);
}

TEST_F(DiaBgfx_DynTexCounterWiringTest, ColourMapFactoryCountsUpdatesButNotTheInitialUpload)
{
    if (!RequireDevice()) GTEST_SKIP() << mDevice.FailureReason();
    BgfxCellFieldGpuColourMapFactory factory;
    uint32_t counter = 0;
    factory.SetUpdateCounter(&counter);
    const uint32_t texels[4] = { 0xFF0000FFu, 0x00FF00FFu, 0x0000FFFFu, 0x10203040u };
    CellFieldGpuColourMapHandle h = 0;
    ASSERT_TRUE(factory.CreateRgba8(4, texels, 4, false, h));
    EXPECT_EQ(0u, counter);

    factory.UpdateRgba8(h, texels, 4);
    EXPECT_EQ(1u, counter);

    factory.UpdateRgba8(h, texels, 3);                      // wrong count: rejected
    factory.UpdateRgba8(h + 1000u, texels, 4);              // unknown handle: rejected
    EXPECT_EQ(1u, counter);
    factory.Destroy(h);
}

TEST_F(DiaBgfx_DynTexCounterWiringTest, ColourMapFactoryCounterSetAfterCreateReachesExistingTexture)
{
    if (!RequireDevice()) GTEST_SKIP() << mDevice.FailureReason();
    BgfxCellFieldGpuColourMapFactory factory;
    const uint32_t texels[2] = { 0x11223344u, 0x55667788u };
    CellFieldGpuColourMapHandle h = 0;
    ASSERT_TRUE(factory.CreateRgba8(2, texels, 2, true, h));

    uint32_t counter = 0;
    factory.SetUpdateCounter(&counter);
    factory.UpdateRgba8(h, texels, 2);
    EXPECT_EQ(1u, counter);
    factory.Destroy(h);
}

namespace
{
    // Creates one Float layer, then pushes one value update, draining each time.
    struct RendererRig
    {
        CellFieldRegistry registry;
        CellFieldRenderer renderer{ 8, nullptr, &registry };
        HexDescStorage storage;
        Dia::Core::CellFieldLayerHandle handle;

        void CreateLayer()
        {
            Dia::Geometry2D::HexTopology topo(4, 4);
            CellGridDesc d = HexTopologyToCellGridDesc(topo, 1.0f, storage);
            ASSERT_TRUE(registry.CreateLayer(d, CellFieldValueKind::Float, handle).ok);
            renderer.DrainRegistry();
        }

        void PushValues()
        {
            std::vector<float> values(16, 0.25f);
            ASSERT_TRUE(registry.Update(handle, values.data(), 16).ok);
            renderer.DrainRegistry();
        }
    };
}

TEST_F(DiaBgfx_DynTexCounterWiringTest, RendererCounterSetBeforeLayerCreationCountsLayerUpdates)
{
    if (!RequireDevice()) GTEST_SKIP() << mDevice.FailureReason();
    RendererRig rig;
    uint32_t counter = 0;
    rig.renderer.SetDynTexUpdateCounter(&counter);
    rig.CreateLayer();
    const uint32_t afterCreate = counter;
    rig.PushValues();
    EXPECT_EQ(afterCreate + 1u, counter);
    rig.PushValues();
    EXPECT_EQ(afterCreate + 2u, counter);
}

TEST_F(DiaBgfx_DynTexCounterWiringTest, RendererCounterSetAfterLayerCreationReachesTheExistingTexture)
{
    if (!RequireDevice()) GTEST_SKIP() << mDevice.FailureReason();
    RendererRig rig;
    rig.CreateLayer();
    rig.PushValues();   // no counter yet

    uint32_t counter = 0;
    rig.renderer.SetDynTexUpdateCounter(&counter);
    EXPECT_EQ(0u, counter);
    rig.PushValues();
    EXPECT_EQ(1u, counter);
}
