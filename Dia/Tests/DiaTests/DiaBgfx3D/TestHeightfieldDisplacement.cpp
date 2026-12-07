// TestHeightfieldDisplacement.cpp - Feature E task 2: CPU reference of the heightfield.sh
// displacement (AC 4), the uniform packing and the Draw argument handling that needs no GPU.

#include <gtest/gtest.h>
#include <DiaBgfx3D/HeightfieldMesh.h>
#include <DiaBgfx3D/RenderPipeline.h>

#include <cmath>

using namespace Dia::Bgfx3D;

namespace
{
    // 6 x 5 field, 2 texels per unit => 3 x 2.5 world units. A ramp in x plus a bump.
    constexpr uint32_t kW = 6;
    constexpr uint32_t kH = 5;
    constexpr float kTpu = 2.0f;

    struct Field
    {
        float h[kW * kH];
        Field()
        {
            for (uint32_t j = 0; j < kH; ++j)
                for (uint32_t i = 0; i < kW; ++i)
                {
                    float v = 0.25f * static_cast<float>(i);                     // ramp
                    if (i == 3 && j == 2) v += 2.0f;                             // bump
                    h[j * kW + i] = v;
                }
        }
    };

    HeightfieldChunkTable MakeTable()
    {
        HeightfieldChunkTable t;
        HeightfieldParams p;
        p.chunkVerts = 8;
        p.vertsPerUnit = 4.0f;
        EXPECT_TRUE(BuildHeightfieldChunkTable(HeightfieldExtent{ 3.0f, 2.5f }, p, t));
        return t;
    }
}

TEST(HeightfieldDisplacement, DisplacedHeightIsNegativeScaleTimesHeight)
{
    EXPECT_FLOAT_EQ(DisplacedHeight(2.0f, 3.0f), -6.0f);
    EXPECT_FLOAT_EQ(DisplacedHeight(0.0f, 5.0f), 0.0f);   // scale 0 flattens the field
    EXPECT_FLOAT_EQ(DisplacedHeight(1.5f, -2.0f), 3.0f);  // negative height goes down (+z)
    EXPECT_LT(DisplacedHeight(1.0f, 1.0f), 0.0f);         // raised = negative z = up
}

TEST(HeightfieldDisplacement, DisplacedZEqualsMinusScaleTimesHeightAt)
{
    const Field f;
    const float scales[] = { 0.0f, 0.5f, 1.0f, 3.25f };
    for (float s : scales)
        for (float y = 0.05f; y < 2.5f; y += 0.17f)
            for (float x = 0.05f; x < 3.0f; x += 0.13f)
            {
                const HeightfieldPoint p = DisplacedPosition(f.h, kW, kH, kTpu, s, x, y);
                EXPECT_FLOAT_EQ(p.x, x);
                EXPECT_FLOAT_EQ(p.y, y);
                EXPECT_NEAR(p.z, -s * HeightAt(f.h, kW, kH, kTpu, x, y), 1e-5f);
            }
}

TEST(HeightfieldDisplacement, DisplacedZAtTexelCentreIsTheTexel)
{
    const Field f;
    // Texel (3, 2) is the bump: ramp 0.75 + 2.
    const float x = (3.0f + 0.5f) / kTpu;
    const float y = (2.0f + 0.5f) / kTpu;
    EXPECT_NEAR(DisplacedPosition(f.h, kW, kH, kTpu, 2.0f, x, y).z, -2.0f * 2.75f, 1e-4f);
}

TEST(HeightfieldDisplacement, DisplacedPositionOutsideTheFieldIsAtZeroHeight)
{
    const Field f;
    EXPECT_FLOAT_EQ(DisplacedPosition(f.h, kW, kH, kTpu, 2.0f, -1.0f, 1.0f).z, 0.0f);
    EXPECT_FLOAT_EQ(DisplacedPosition(f.h, kW, kH, kTpu, 2.0f, 1.0f, 99.0f).z, 0.0f);
    EXPECT_FLOAT_EQ(DisplacedPosition(nullptr, kW, kH, kTpu, 2.0f, 1.0f, 1.0f).z, 0.0f);
}

TEST(HeightfieldDisplacement, NormalOfAFlatFieldPointsUp)
{
    float flat[kW * kH] = {};
    for (float& v : flat) v = 1.0f;
    float n[3];
    DisplacedNormal(flat, kW, kH, kTpu, 2.0f, 1.5f, 1.25f, n);
    EXPECT_NEAR(n[0], 0.0f, 1e-6f);
    EXPECT_NEAR(n[1], 0.0f, 1e-6f);
    EXPECT_NEAR(n[2], -1.0f, 1e-6f);
}

TEST(HeightfieldDisplacement, NormalOfAnXRampLeansAgainstTheSlope)
{
    // Height 0.25 per texel = 0.5 per world unit along x; scale 2 => surface z falls 1 per unit x
    // (rises, since -z is up). The up normal tilts towards -x (downhill in the raised direction).
    const Field f;
    float n[3];
    DisplacedNormal(f.h, kW, kH, kTpu, 2.0f, 1.0f, 0.5f, n);   // columns 1..2 only: clear of the bump (3, 2)
    const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    EXPECT_NEAR(len, 1.0f, 1e-5f);
    EXPECT_LT(n[2], 0.0f);                 // faces up
    EXPECT_NEAR(n[0] / n[2], 1.0f, 1e-4f); // -s*hx / -1 = s*hx = 2 * 0.5
    EXPECT_NEAR(n[1], 0.0f, 1e-6f);
}

TEST(HeightfieldDisplacement, NormalOfInvalidInputIsUp)
{
    float n[3] = { 9.0f, 9.0f, 9.0f };
    DisplacedNormal(nullptr, kW, kH, kTpu, 2.0f, 1.0f, 1.0f, n);
    EXPECT_FLOAT_EQ(n[0], 0.0f);
    EXPECT_FLOAT_EQ(n[1], 0.0f);
    EXPECT_FLOAT_EQ(n[2], -1.0f);
}

TEST(HeightfieldUniforms, PackChunkOriginExtentAndParams)
{
    const HeightfieldChunkTable t = MakeTable();
    ASSERT_GT(t.chunkCount, 1u);
    HeightfieldHeightSource src;
    src.textureIdx = 7; src.texW = kW; src.texH = kH; src.texelsPerUnit = kTpu;
    const HeightfieldChunk& c = t.chunks[1];
    const HeightfieldUniformBlock u = BuildHeightfieldUniforms(t, c, src, 3.5f, HeightfieldMaterial());
    EXPECT_FLOAT_EQ(u.params[0], 3.5f);
    EXPECT_FLOAT_EQ(u.params[1], kTpu);
    EXPECT_FLOAT_EQ(u.params[2], static_cast<float>(kW));
    EXPECT_FLOAT_EQ(u.params[3], static_cast<float>(kH));
    EXPECT_FLOAT_EQ(u.chunk[0], static_cast<float>(c.gridX) * t.step);
    EXPECT_FLOAT_EQ(u.chunk[1], static_cast<float>(c.gridY) * t.step);
    EXPECT_FLOAT_EQ(u.chunk[2], 3.0f);
    EXPECT_FLOAT_EQ(u.chunk[3], 2.5f);
}

TEST(HeightfieldUniforms, PackMaterialAndNormaliseTheLight)
{
    const HeightfieldChunkTable t = MakeTable();
    HeightfieldMaterial m;
    m.baseColour[0] = 0.1f; m.baseColour[1] = 0.2f; m.baseColour[2] = 0.3f; m.baseColour[3] = 0.4f;
    m.lightDir[0] = 3.0f; m.lightDir[1] = 0.0f; m.lightDir[2] = -4.0f;
    m.ambient = 0.25f; m.diffuse = 0.5f;
    const HeightfieldUniformBlock u = BuildHeightfieldUniforms(t, t.chunks[0], HeightfieldHeightSource(), 1.0f, m);
    EXPECT_FLOAT_EQ(u.base[0], 0.1f);
    EXPECT_FLOAT_EQ(u.base[3], 0.4f);
    EXPECT_NEAR(u.light[0], 0.6f, 1e-6f);
    EXPECT_NEAR(u.light[2], -0.8f, 1e-6f);
    EXPECT_FLOAT_EQ(u.light[3], 0.25f);
    EXPECT_FLOAT_EQ(u.shade[0], 0.5f);
}

TEST(HeightfieldUniforms, ZeroLightDirectionMeansStraightUp)
{
    const HeightfieldChunkTable t = MakeTable();
    HeightfieldMaterial m;
    m.lightDir[0] = m.lightDir[1] = m.lightDir[2] = 0.0f;
    const HeightfieldUniformBlock u = BuildHeightfieldUniforms(t, t.chunks[0], HeightfieldHeightSource(), 1.0f, m);
    EXPECT_FLOAT_EQ(u.light[0], 0.0f);
    EXPECT_FLOAT_EQ(u.light[1], 0.0f);
    EXPECT_FLOAT_EQ(u.light[2], -1.0f);
}

TEST(HeightfieldDrawCheck, EmptyCountIsANoOpEvenWithNullIds)
{
    const HeightfieldChunkTable t = MakeTable();
    EXPECT_EQ(CheckHeightfieldDraw(t, nullptr, 0), HeightfieldDrawCheck::Empty);
    const uint32_t ids[1] = { 0 };
    EXPECT_EQ(CheckHeightfieldDraw(t, ids, 0), HeightfieldDrawCheck::Empty);
}

TEST(HeightfieldDrawCheck, NullIdsWithCountIsRejected)
{
    const HeightfieldChunkTable t = MakeTable();
    EXPECT_EQ(CheckHeightfieldDraw(t, nullptr, 3), HeightfieldDrawCheck::NullIds);
}

TEST(HeightfieldDrawCheck, InvalidChunkIdIsRejected)
{
    const HeightfieldChunkTable t = MakeTable();
    const uint32_t okIds[2] = { 0, t.chunkCount - 1 };
    EXPECT_EQ(CheckHeightfieldDraw(t, okIds, 2), HeightfieldDrawCheck::Ok);
    const uint32_t bad[2] = { 0, t.chunkCount };
    EXPECT_EQ(CheckHeightfieldDraw(t, bad, 2), HeightfieldDrawCheck::InvalidChunk);
    const uint32_t huge[1] = { 0xFFFFFFFFu };
    EXPECT_EQ(CheckHeightfieldDraw(t, huge, 1), HeightfieldDrawCheck::InvalidChunk);
}

TEST(HeightfieldDrawCheck, AnyIdIsInvalidOnAnEmptyTable)
{
    const HeightfieldChunkTable empty;
    const uint32_t ids[1] = { 0 };
    EXPECT_EQ(CheckHeightfieldDraw(empty, ids, 1), HeightfieldDrawCheck::InvalidChunk);
}

TEST(HeightfieldDraw, EmptyCountDrawsNothingAndIsNotARejection)
{
    HeightfieldMesh mesh;
    const HeightfieldMaterial m;
    EXPECT_EQ(mesh.Draw(nullptr, 0, m, false), 0u);
    EXPECT_EQ(mesh.RejectedDrawCount(), 0u);
}

TEST(HeightfieldDraw, NullIdsWithCountIsRejected)
{
    HeightfieldMesh mesh;
    const HeightfieldMaterial m;
    EXPECT_EQ(mesh.Draw(nullptr, 4, m, false), 0u);
    EXPECT_EQ(mesh.RejectedDrawCount(), 1u);
}

TEST(HeightfieldDraw, InvalidChunkIdIsRejected)
{
    HeightfieldMesh mesh;   // never built: no chunk id is valid
    const HeightfieldMaterial m;
    const uint32_t ids[1] = { 0 };
    EXPECT_EQ(mesh.Draw(ids, 1, m, true), 0u);
    EXPECT_EQ(mesh.RejectedDrawCount(), 1u);
    EXPECT_EQ(mesh.LastChunksDrawn(), 0u);
}

TEST(HeightfieldDraw, HeightScaleAndSourceAreStoredWithoutAGpu)
{
    HeightfieldMesh mesh;
    mesh.SetHeightScale(2.5f);
    EXPECT_FLOAT_EQ(mesh.HeightScale(), 2.5f);
    EXPECT_FALSE(mesh.IsGpuReady());
}

TEST(HeightfieldHeightSource, ValidityNeedsTextureSizeAndDensity)
{
    HeightfieldHeightSource s;
    EXPECT_FALSE(s.IsValid());
    s.textureIdx = 3; s.texW = 4; s.texH = 4; s.texelsPerUnit = 1.0f;
    EXPECT_TRUE(s.IsValid());
    s.texelsPerUnit = 0.0f;
    EXPECT_FALSE(s.IsValid());
}

TEST(HeightfieldView, DefaultPipelineMapsToTheOpaqueView)
{
    RenderPipeline pipeline;
    EXPECT_EQ(HeightfieldViewForPipeline(pipeline), pipeline.ViewIdForLayer(Dia::Core::StringCRC("opaque")));
}
