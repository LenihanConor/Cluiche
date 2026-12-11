// TestHeightfieldMesh.cpp - pure CPU part of the chunked heightfield mesh (no GPU needed):
// chunk limits (AC 1), coverage (AC 2), seamless borders (AC 3), index winding, params
// validation and the axis convention (ODQ 2).

#include <gtest/gtest.h>
#include <DiaBgfx3D/HeightfieldMesh.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaMaths/Core/Angle.h>
#include <DiaMaths/Vector/Vector3D.h>
#include <DiaMaths/Vector/Vector4D.h>
#include <DiaObservation/Metric/Gauge.h>

#include <cmath>
#include <limits>
#include <memory>

using namespace Dia::Bgfx3D;

namespace
{
    // The table is ~45 KB; keep it off the stack.
    std::unique_ptr<HeightfieldChunkTable> MakeTable(float ex, float ey, const HeightfieldParams& p = HeightfieldParams())
    {
        std::unique_ptr<HeightfieldChunkTable> t(new HeightfieldChunkTable());
        HeightfieldExtent e = { ex, ey };
        if (!BuildHeightfieldChunkTable(e, p, *t)) return nullptr;
        return t;
    }
}

TEST(HeightfieldChunks, DefaultParams)
{
    HeightfieldParams p;
    EXPECT_EQ(128u, p.chunkVerts);
    EXPECT_FLOAT_EQ(4.0f, p.vertsPerUnit);
    EXPECT_FLOAT_EQ(400.0f, p.skirtMargin);
    EXPECT_TRUE(p.skirt);
}

TEST(HeightfieldChunks, NoChunkExceeds16BitLimitsAt157x112)
{
    auto t = MakeTable(157.0f, 112.0f);
    ASSERT_NE(nullptr, t);
    // 629 x 449 vertices, 127 cells per chunk: 5 x 4 = 20 chunks.
    EXPECT_EQ(5u, t->chunksX);
    EXPECT_EQ(4u, t->chunksY);
    EXPECT_EQ(20u, t->chunkCount);
    for (uint32_t k = 0; k < t->chunkCount; ++k)
    {
        const HeightfieldChunk& c = t->chunks[k];
        EXPECT_LE(c.VertexCount(), 65535u);
        EXPECT_LE(c.nx * 1u, t->chunkVerts);
        EXPECT_LE(c.ny * 1u, t->chunkVerts);
        // Highest index referenced inside the shared full-grid vertex buffer fits uint16.
        EXPECT_LE(t->chunkVerts * t->chunkVerts, 65536u);
        EXPECT_EQ((c.nx - 1) * (c.ny - 1) * 6, c.indexCount);
    }
}

TEST(HeightfieldChunks, MaxChunkVertsStillFits16Bit)
{
    HeightfieldParams p;
    p.chunkVerts = kHeightfieldMaxChunkVerts;
    auto t = MakeTable(300.0f, 200.0f, p);
    ASSERT_NE(nullptr, t);
    for (uint32_t k = 0; k < t->chunkCount; ++k) EXPECT_LE(t->chunks[k].VertexCount(), 65535u);
}

TEST(HeightfieldChunks, CoverageIsExactForOddSizes)
{
    const float sizes[][2] = { {157.0f, 112.0f}, {1.0f, 1.0f}, {0.3f, 0.3f}, {31.75f, 31.75f}, {32.0f, 7.1f},
                               {31.9f, 31.9f}, {127.0f, 127.25f}, {33.33f, 99.99f}, {500.0f, 0.5f} };
    for (const auto& s : sizes)
    {
        auto t = MakeTable(s[0], s[1]);
        ASSERT_NE(nullptr, t) << s[0] << "x" << s[1];

        // Every global vertex column/row is owned by the chunk grid: chunks tile cells without
        // gaps or overlap (consecutive chunks start exactly chunkVerts-1 cells apart and the
        // last one ends at the last vertex).
        uint32_t cellsCoveredX = 0;
        for (uint32_t cx = 0; cx < t->chunksX; ++cx)
        {
            const HeightfieldChunk& c = t->chunks[cx];
            EXPECT_EQ(cellsCoveredX, c.gridX) << s[0] << "x" << s[1];
            cellsCoveredX += c.nx - 1;
        }
        EXPECT_EQ(t->gridVertsX - 1, cellsCoveredX) << s[0] << "x" << s[1];
        uint32_t cellsCoveredY = 0;
        for (uint32_t cy = 0; cy < t->chunksY; ++cy)
        {
            const HeightfieldChunk& c = t->chunks[cy * t->chunksX];
            EXPECT_EQ(cellsCoveredY, c.gridY) << s[0] << "x" << s[1];
            cellsCoveredY += c.ny - 1;
        }
        EXPECT_EQ(t->gridVertsY - 1, cellsCoveredY) << s[0] << "x" << s[1];

        // World rects: first starts at 0, last ends exactly on the extent, neighbours abut.
        EXPECT_FLOAT_EQ(0.0f, t->chunks[0].minX);
        EXPECT_FLOAT_EQ(0.0f, t->chunks[0].minY);
        const HeightfieldChunk& last = t->chunks[t->chunkCount - 1];
        EXPECT_FLOAT_EQ(s[0], last.maxX);
        EXPECT_FLOAT_EQ(s[1], last.maxY);
        for (uint32_t cy = 0; cy < t->chunksY; ++cy)
            for (uint32_t cx = 0; cx + 1 < t->chunksX; ++cx)
                EXPECT_FLOAT_EQ(t->chunks[cy * t->chunksX + cx].maxX, t->chunks[cy * t->chunksX + cx + 1].minX);
        for (uint32_t cy = 0; cy + 1 < t->chunksY; ++cy)
            for (uint32_t cx = 0; cx < t->chunksX; ++cx)
                EXPECT_FLOAT_EQ(t->chunks[cy * t->chunksX + cx].maxY, t->chunks[(cy + 1) * t->chunksX + cx].minY);

        // Grid has enough vertices to span the extent at the requested density.
        EXPECT_GE((t->gridVertsX - 1) * t->step, s[0] - 1e-4f);
        EXPECT_LT((t->gridVertsX - 2) * t->step, s[0]);
    }
}

TEST(HeightfieldChunks, ExactMultipleHasNoPartialChunks)
{
    // 127 cells per chunk at 4 verts/unit = 31.75 units per chunk.
    auto t = MakeTable(63.5f, 31.75f);
    ASSERT_NE(nullptr, t);
    EXPECT_EQ(2u, t->chunksX);
    EXPECT_EQ(1u, t->chunksY);
    for (uint32_t k = 0; k < t->chunkCount; ++k)
    {
        EXPECT_EQ(128u, t->chunks[k].nx);
        EXPECT_EQ(128u, t->chunks[k].ny);
        EXPECT_EQ(0u, t->chunks[k].shape);
    }
}

TEST(HeightfieldChunks, PartialShapesAreFlagged)
{
    auto t = MakeTable(40.0f, 40.0f); // 160 cells -> 2 x 2 chunks, second is partial in each axis
    ASSERT_NE(nullptr, t);
    ASSERT_EQ(4u, t->chunkCount);
    EXPECT_EQ(0u, t->chunks[0].shape);
    EXPECT_EQ(1u, t->chunks[1].shape);
    EXPECT_EQ(2u, t->chunks[2].shape);
    EXPECT_EQ(3u, t->chunks[3].shape);
    EXPECT_EQ(161u - 127u, t->chunks[1].nx);
}

TEST(HeightfieldChunks, BorderVerticesMatchBetweenNeighbours)
{
    const float sizes[][2] = { {157.0f, 112.0f}, {33.33f, 99.99f}, {64.0f, 64.0f} };
    for (const auto& s : sizes)
    {
        auto t = MakeTable(s[0], s[1]);
        ASSERT_NE(nullptr, t);
        for (uint32_t cy = 0; cy < t->chunksY; ++cy)
        {
            for (uint32_t cx = 0; cx < t->chunksX; ++cx)
            {
                const HeightfieldChunk& a = t->chunks[cy * t->chunksX + cx];
                if (cx + 1 < t->chunksX)
                {
                    const HeightfieldChunk& b = t->chunks[cy * t->chunksX + cx + 1];
                    ASSERT_EQ(a.ny, b.ny);
                    for (uint32_t j = 0; j < a.ny; ++j)
                    {
                        float ax, ay, bx, by;
                        t->VertexPosition(a, a.nx - 1, j, ax, ay);
                        t->VertexPosition(b, 0, j, bx, by);
                        EXPECT_NEAR(ax, bx, 1e-5f);
                        EXPECT_NEAR(ay, by, 1e-5f);
                    }
                }
                if (cy + 1 < t->chunksY)
                {
                    const HeightfieldChunk& b = t->chunks[(cy + 1) * t->chunksX + cx];
                    ASSERT_EQ(a.nx, b.nx);
                    for (uint32_t i = 0; i < a.nx; ++i)
                    {
                        float ax, ay, bx, by;
                        t->VertexPosition(a, i, a.ny - 1, ax, ay);
                        t->VertexPosition(b, i, 0, bx, by);
                        EXPECT_NEAR(ax, bx, 1e-5f);
                        EXPECT_NEAR(ay, by, 1e-5f);
                    }
                }
            }
        }
    }
}

TEST(HeightfieldChunks, LastVertexIsClampedToExtent)
{
    auto t = MakeTable(10.1f, 10.1f);
    ASSERT_NE(nullptr, t);
    float x, y;
    const HeightfieldChunk& c = t->chunks[t->chunkCount - 1];
    t->VertexPosition(c, c.nx - 1, c.ny - 1, x, y);
    EXPECT_FLOAT_EQ(10.1f, x);
    EXPECT_FLOAT_EQ(10.1f, y);
}

TEST(HeightfieldChunks, InvalidParamsAreRejected)
{
    HeightfieldChunkTable* t = new HeightfieldChunkTable();
    std::unique_ptr<HeightfieldChunkTable> guard(t);
    HeightfieldExtent ok = { 10.0f, 10.0f };
    HeightfieldParams p;
    EXPECT_TRUE(BuildHeightfieldChunkTable(ok, p, *t));

    p = HeightfieldParams(); p.chunkVerts = 1;   EXPECT_FALSE(BuildHeightfieldChunkTable(ok, p, *t));
    p = HeightfieldParams(); p.chunkVerts = 0;   EXPECT_FALSE(BuildHeightfieldChunkTable(ok, p, *t));
    p = HeightfieldParams(); p.chunkVerts = 256; EXPECT_FALSE(BuildHeightfieldChunkTable(ok, p, *t));
    p = HeightfieldParams(); p.chunkVerts = 2; p.vertsPerUnit = 1.0f; EXPECT_TRUE(BuildHeightfieldChunkTable(ok, p, *t)); // 10x10 chunks
    p = HeightfieldParams(); p.chunkVerts = 255; EXPECT_TRUE(BuildHeightfieldChunkTable(ok, p, *t));
    p = HeightfieldParams(); p.vertsPerUnit = 0.0f;  EXPECT_FALSE(BuildHeightfieldChunkTable(ok, p, *t));
    p = HeightfieldParams(); p.vertsPerUnit = -1.0f; EXPECT_FALSE(BuildHeightfieldChunkTable(ok, p, *t));
    p = HeightfieldParams();
    HeightfieldExtent bad = { 0.0f, 10.0f };  EXPECT_FALSE(BuildHeightfieldChunkTable(bad, p, *t));
    bad = { 10.0f, -5.0f };                   EXPECT_FALSE(BuildHeightfieldChunkTable(bad, p, *t));
    bad = { NAN, 10.0f };                     EXPECT_FALSE(BuildHeightfieldChunkTable(bad, p, *t));
    EXPECT_FALSE(IsValidHeightfield(bad, p));
}

TEST(HeightfieldChunks, TooManyChunksIsRejected)
{
    HeightfieldParams p;
    HeightfieldChunkTable* raw = new HeightfieldChunkTable();
    std::unique_ptr<HeightfieldChunkTable> t(raw);
    HeightfieldExtent huge = { 5000.0f, 5000.0f }; // > 1024 chunks at defaults
    EXPECT_FALSE(BuildHeightfieldChunkTable(huge, p, *t));
    EXPECT_EQ(0u, t->chunkCount);
}

TEST(HeightfieldChunks, RejectedBuildLeavesTableUntouched)
{
    auto t = MakeTable(10.0f, 10.0f);
    ASSERT_NE(nullptr, t);
    const uint32_t before = t->chunkCount;
    HeightfieldParams p; p.chunkVerts = 1;
    HeightfieldExtent e = { 10.0f, 10.0f };
    EXPECT_FALSE(BuildHeightfieldChunkTable(e, p, *t));
    EXPECT_EQ(before, t->chunkCount);
}

TEST(HeightfieldMeshBuild, InvalidParamsReturnFalseWithoutGpu)
{
    HeightfieldMesh mesh;
    HeightfieldParams p; p.chunkVerts = 1;
    HeightfieldExtent e = { 10.0f, 10.0f };
    EXPECT_FALSE(mesh.Build(e, p));
    EXPECT_EQ(0u, mesh.ChunkCount());
    EXPECT_FALSE(mesh.HasGpuBuffers());
    p = HeightfieldParams();
    e = { -1.0f, 10.0f };
    EXPECT_FALSE(mesh.Build(e, p));
    EXPECT_EQ(0u, mesh.ChunkCount());
}

TEST(HeightfieldIndices, CountAndRange)
{
    uint16_t idx[6 * 3 * 2];
    EXPECT_EQ(36u, HeightfieldIndexCount(4, 3));
    EXPECT_EQ(36u, BuildHeightfieldIndices(4, 3, 8, idx, 36));
    for (uint32_t k = 0; k < 36; ++k)
    {
        EXPECT_LT(idx[k] % 8u, 4u);   // stays inside the sub-grid columns
        EXPECT_LT(idx[k] / 8u, 3u);   // and rows
    }
    EXPECT_EQ(0u, BuildHeightfieldIndices(4, 3, 8, idx, 35)); // capacity too small
    EXPECT_EQ(0u, BuildHeightfieldIndices(1, 3, 8, idx, 36)); // degenerate grid
    EXPECT_EQ(0u, BuildHeightfieldIndices(9, 3, 8, idx, 36)); // wider than stride
    EXPECT_EQ(0u, HeightfieldIndexCount(1, 5));
}

TEST(HeightfieldIndices, EveryCellCoveredOnceAndFacesUp)
{
    // 3x3 verts -> 4 cells -> 8 triangles; check the -Z (up) face is front-facing:
    // normal = (b-a) x (c-a) must have negative z for a CCW triangle seen from -Z.
    uint16_t idx[24];
    ASSERT_EQ(24u, BuildHeightfieldIndices(3, 3, 3, idx, 24));
    float area = 0.0f;
    for (uint32_t t = 0; t < 8; ++t)
    {
        const float ax = static_cast<float>(idx[t * 3 + 0] % 3), ay = static_cast<float>(idx[t * 3 + 0] / 3);
        const float bx = static_cast<float>(idx[t * 3 + 1] % 3), by = static_cast<float>(idx[t * 3 + 1] / 3);
        const float cx = static_cast<float>(idx[t * 3 + 2] % 3), cy = static_cast<float>(idx[t * 3 + 2] / 3);
        const float crossZ = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
        // Grid plane is z = 0 with +z toward the ground, so crossZ > 0 means the normal points
        // along +z (down); CCW as seen from the up side (-z) is crossZ < 0 in this x/y frame
        // only if the pair is wound the other way. Pin the actual sign: front face = up = -z.
        EXPECT_LT(crossZ, 0.0f);
        area += -crossZ * 0.5f;
    }
    EXPECT_FLOAT_EQ(4.0f, area);
}

// ---- Axis convention (ODQ 2) ---------------------------------------------------------
// World is y-down with negative z up. A raised vertex is (x, y, -h).

namespace
{
    bool Project(const Dia::Graphics3D::Camera3D& cam, float x, float y, float z, float& ndcX, float& ndcY, float& ndcZ)
    {
        Dia::Maths::Vector4D v(x, y, z, 1.0f);
        const Dia::Maths::Vector4D view = cam.view.TransformVector4(v);
        const Dia::Maths::Vector4D clip = cam.projection.TransformVector4(view);
        if (clip.W() <= 0.0f) return false;
        ndcX = clip.X() / clip.W();
        ndcY = clip.Y() / clip.W();
        ndcZ = clip.Z() / clip.W();
        return true;
    }
}

TEST(HeightfieldAxes, NegativeZIsUpAndYIsDownOnScreen)
{
    Dia::Graphics3D::Camera3D cam;
    // Tilted view from the south (large y) and above (negative z), looking at the field centre.
    cam.SetView(Dia::Maths::Vector3D(50.0f, 110.0f, -60.0f), Dia::Maths::Vector3D(50.0f, 50.0f, 0.0f),
                Dia::Maths::Vector3D(0.0f, 0.0f, -1.0f));
    cam.SetPerspective(Dia::Maths::Angle::FromDegrees(50.0f), 1.0f, 0.1f, 1000.0f);

    float cx, cy, cz;
    ASSERT_TRUE(Project(cam, 50.0f, 50.0f, 0.0f, cx, cy, cz));
    EXPECT_NEAR(0.0f, cx, 1e-4f);            // the target projects to the screen centre
    EXPECT_NEAR(0.0f, cy, 1e-4f);

    float hx, hy, hz;
    ASSERT_TRUE(Project(cam, 50.0f, 50.0f, -10.0f, hx, hy, hz)); // height 10 = z of -10
    EXPECT_GT(hy, cy);                       // raised point is higher on screen
    EXPECT_NEAR(cx, hx, 1e-4f);

    float lx, ly, lz;
    ASSERT_TRUE(Project(cam, 50.0f, 50.0f, 10.0f, lx, ly, lz)); // +z is below the ground
    EXPECT_LT(ly, cy);

    float rx, ry, rz;
    ASSERT_TRUE(Project(cam, 60.0f, 50.0f, 0.0f, rx, ry, rz)); // larger x is screen right
    EXPECT_GT(rx, cx);

    float nx, ny, nz;
    ASSERT_TRUE(Project(cam, 50.0f, 60.0f, 0.0f, nx, ny, nz)); // larger y is nearer the viewer / lower
    EXPECT_LT(ny, cy);
    ASSERT_TRUE(Project(cam, 50.0f, 40.0f, 0.0f, nx, ny, nz)); // smaller y is farther / higher
    EXPECT_GT(ny, cy);
}

TEST(HeightfieldAxes, TopDownViewHasXRightYDown)
{
    Dia::Graphics3D::Camera3D cam;
    cam.SetView(Dia::Maths::Vector3D(50.0f, 50.0f, -100.0f), Dia::Maths::Vector3D(50.0f, 50.0f, 0.0f),
                Dia::Maths::Vector3D(0.0f, -1.0f, 0.0f));
    cam.SetPerspective(Dia::Maths::Angle::FromDegrees(50.0f), 1.0f, 0.1f, 1000.0f);

    float cx, cy, cz, ax, ay, az;
    ASSERT_TRUE(Project(cam, 50.0f, 50.0f, 0.0f, cx, cy, cz));
    ASSERT_TRUE(Project(cam, 60.0f, 50.0f, 0.0f, ax, ay, az));
    EXPECT_GT(ax, cx);                        // +x right
    EXPECT_NEAR(cy, ay, 1e-4f);
    ASSERT_TRUE(Project(cam, 50.0f, 60.0f, 0.0f, ax, ay, az));
    EXPECT_LT(ay, cy);                        // +y down the screen
    // Raising the point (z = -h) moves it toward the camera: smaller depth.
    float hx, hy, hz;
    ASSERT_TRUE(Project(cam, 50.0f, 50.0f, -10.0f, hx, hy, hz));
    EXPECT_LT(hz, cz);
}

// ---- Horizon skirt (Feature E task 3) ---------------------------------------------------

namespace
{
    float SkirtTriCross(const HeightfieldSkirtGeometry& g, uint32_t t)
    {
        const float* a = g.positions[g.indices[t * 3 + 0]];
        const float* b = g.positions[g.indices[t * 3 + 1]];
        const float* c = g.positions[g.indices[t * 3 + 2]];
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    }

    // Area of the intersection of triangle t with the axis-aligned rectangle [0,ex] x [0,ey], by sampling
    // a fine grid of points inside the triangle's bounding box.
    bool SkirtTriOverlapsField(const HeightfieldSkirtGeometry& g, uint32_t t, float ex, float ey)
    {
        const float* p[3] = { g.positions[g.indices[t * 3]], g.positions[g.indices[t * 3 + 1]], g.positions[g.indices[t * 3 + 2]] };
        const int n = 40;
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i + j <= n; ++i)
            {
                // Strictly interior barycentric samples.
                const float u = (static_cast<float>(i) + 0.3f) / (n + 1.0f), v = (static_cast<float>(j) + 0.3f) / (n + 1.0f);
                const float w = 1.0f - u - v;
                if (w <= 0.0f) continue;
                const float x = u * p[0][0] + v * p[1][0] + w * p[2][0];
                const float y = u * p[0][1] + v * p[1][1] + w * p[2][1];
                if (x > 1e-4f && x < ex - 1e-4f && y > 1e-4f && y < ey - 1e-4f) return true;
            }
        return false;
    }
}

TEST(HeightfieldSkirt, EnabledOnlyWithSkirtFlagAndPositiveMargin)
{
    HeightfieldParams p;
    EXPECT_TRUE(HeightfieldSkirtEnabled(p));
    EXPECT_FLOAT_EQ(400.0f, p.skirtMargin);
    p.skirt = false;
    EXPECT_FALSE(HeightfieldSkirtEnabled(p));
    p.skirt = true;
    p.skirtMargin = 0.0f;
    EXPECT_FALSE(HeightfieldSkirtEnabled(p));
    p.skirtMargin = -5.0f;
    EXPECT_FALSE(HeightfieldSkirtEnabled(p));
    p.skirtMargin = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(HeightfieldSkirtEnabled(p));
}

TEST(HeightfieldSkirt, MarginZeroOrInvalidExtentYieldsNoGeometry)
{
    HeightfieldSkirtGeometry g;
    EXPECT_FALSE(BuildHeightfieldSkirt(HeightfieldExtent{ 10.0f, 8.0f }, 0.0f, g));
    EXPECT_EQ(0u, g.indexCount);
    EXPECT_EQ(0u, g.vertexCount);
    EXPECT_FALSE(BuildHeightfieldSkirt(HeightfieldExtent{ 10.0f, 8.0f }, -1.0f, g));
    EXPECT_FALSE(BuildHeightfieldSkirt(HeightfieldExtent{ 0.0f, 8.0f }, 5.0f, g));
    EXPECT_EQ(0u, g.indexCount);
}

TEST(HeightfieldSkirt, CoversTheMarginFrameExactly)
{
    const float ex = 157.0f, ey = 112.5f, m = 400.0f;
    HeightfieldSkirtGeometry g;
    ASSERT_TRUE(BuildHeightfieldSkirt(HeightfieldExtent{ ex, ey }, m, g));
    ASSERT_EQ(24u, g.indexCount);
    ASSERT_EQ(8u, g.vertexCount);
    double area = 0.0;
    for (uint32_t t = 0; t < g.indexCount / 3; ++t) area += std::fabs(SkirtTriCross(g, t)) * 0.5;
    const double expected = (ex + 2.0 * m) * (ey + 2.0 * m) - static_cast<double>(ex) * ey;
    EXPECT_NEAR(expected, area, expected * 1e-3);
    // All vertices lie on the outer rectangle or the field rectangle.
    for (uint32_t v = 0; v < g.vertexCount; ++v)
    {
        const float x = g.positions[v][0], y = g.positions[v][1];
        const bool outer = (x == -m || x == ex + m) && (y == -m || y == ey + m);
        const bool inner = (x == 0.0f || x == ex) && (y == 0.0f || y == ey);
        EXPECT_TRUE(outer || inner) << v;
    }
}

TEST(HeightfieldSkirt, NoTriangleOverlapsTheFieldInterior)
{
    const float ex = 24.0f, ey = 18.0f;
    HeightfieldSkirtGeometry g;
    ASSERT_TRUE(BuildHeightfieldSkirt(HeightfieldExtent{ ex, ey }, 30.0f, g));
    for (uint32_t t = 0; t < g.indexCount / 3; ++t)
        EXPECT_FALSE(SkirtTriOverlapsField(g, t, ex, ey)) << "triangle " << t;
}

TEST(HeightfieldSkirt, InnerEdgeLiesOnTheFieldEdgeWithoutGap)
{
    // Every edge of the field rectangle is an inner edge of exactly the triangles of one strip: check the four
    // field corners are vertices, and the four field edges are each covered by triangle edges end to end.
    const float ex = 24.0f, ey = 18.0f;
    HeightfieldSkirtGeometry g;
    ASSERT_TRUE(BuildHeightfieldSkirt(HeightfieldExtent{ ex, ey }, 30.0f, g));
    const float corners[4][2] = { { 0, 0 }, { ex, 0 }, { ex, ey }, { 0, ey } };
    for (const auto& c : corners)
    {
        bool found = false;
        for (uint32_t v = 0; v < g.vertexCount; ++v)
            if (g.positions[v][0] == c[0] && g.positions[v][1] == c[1]) found = true;
        EXPECT_TRUE(found) << c[0] << "," << c[1];
    }
    // Each field-edge segment appears as an edge of some triangle (in either direction).
    for (int e = 0; e < 4; ++e)
    {
        const float* a = corners[e];
        const float* b = corners[(e + 1) % 4];
        bool found = false;
        for (uint32_t t = 0; t < g.indexCount / 3; ++t)
            for (int k = 0; k < 3; ++k)
            {
                const float* p = g.positions[g.indices[t * 3 + k]];
                const float* q = g.positions[g.indices[t * 3 + (k + 1) % 3]];
                if ((p[0] == a[0] && p[1] == a[1] && q[0] == b[0] && q[1] == b[1]) ||
                    (p[0] == b[0] && p[1] == b[1] && q[0] == a[0] && q[1] == a[1])) found = true;
            }
        EXPECT_TRUE(found) << "field edge " << e;
    }
}

TEST(HeightfieldSkirt, EveryTriangleFacesUpLikeTheChunks)
{
    HeightfieldSkirtGeometry g;
    ASSERT_TRUE(BuildHeightfieldSkirt(HeightfieldExtent{ 24.0f, 18.0f }, 30.0f, g));
    // Same convention as HeightfieldIndices.EveryCellCoveredOnceAndFacesUp: crossZ < 0 is the -Z (up) face.
    for (uint32_t t = 0; t < g.indexCount / 3; ++t)
        EXPECT_LT(SkirtTriCross(g, t), 0.0f) << "triangle " << t;
}

TEST(HeightfieldSkirt, IndicesFitSixteenBitsAndReferenceValidVertices)
{
    HeightfieldSkirtGeometry g;
    ASSERT_TRUE(BuildHeightfieldSkirt(HeightfieldExtent{ 24.0f, 18.0f }, 1.0e6f, g));
    EXPECT_LE(g.vertexCount, 65536u);
    for (uint32_t i = 0; i < g.indexCount; ++i) EXPECT_LT(g.indices[i], g.vertexCount);
    EXPECT_EQ(0u, g.indexCount % 3u);
}

TEST(HeightfieldSkirt, UniformsAreFlatAtTheBaseHeightAndNeverClamp)
{
    std::unique_ptr<HeightfieldChunkTable> t = MakeTable(24.0f, 18.0f);
    ASSERT_NE(nullptr, t.get());
    HeightfieldHeightSource src;
    src.textureIdx = 3; src.texW = 48; src.texH = 36; src.texelsPerUnit = 2.0f;
    const HeightfieldUniformBlock u = BuildHeightfieldSkirtUniforms(*t, src, 2.0f, HeightfieldMaterial(), 5.0f);
    EXPECT_FLOAT_EQ(1.0f, u.flat[0]);                   // flat mode on
    EXPECT_FLOAT_EQ(-5.0f, u.flat[1]);                  // z = -skirtHeight (negative z is up)
    EXPECT_FLOAT_EQ(0.0f, u.chunk[0]);                  // skirt vertices are world positions
    EXPECT_FLOAT_EQ(0.0f, u.chunk[1]);
    EXPECT_GT(u.chunk[2], 1.0e20f);                     // extent clamp never bites
    EXPECT_GT(u.chunk[3], 1.0e20f);
    EXPECT_FLOAT_EQ(2.0f, u.params[0]);
    // Terrain chunk uniforms stay in sampled mode.
    const HeightfieldUniformBlock c = BuildHeightfieldUniforms(*t, t->chunks[0], src, 2.0f, HeightfieldMaterial());
    EXPECT_FLOAT_EQ(0.0f, c.flat[0]);
}

// ---- Cull (Feature E task 4, AC 6) ----------------------------------------------------------

namespace
{
    // Clip-space inside test (OpenGL volume, tiny tolerance).
    bool InsideClip(const Dia::Graphics3D::Camera3D& cam, float x, float y, float z)
    {
        const Dia::Maths::Vector4D v(x, y, z, 1.0f);
        const Dia::Maths::Vector4D c = cam.projection.TransformVector4(cam.view.TransformVector4(v));
        const float w = c.w;
        if (w <= 0.0f) return false;
        const float e = 0.0f;
        return c.x >= -w - e && c.x <= w + e && c.y >= -w - e && c.y <= w + e && c.z >= -w - e && c.z <= w + e;
    }

    uint32_t NextRand(uint32_t& s) { s = s * 1664525u + 1013904223u; return s >> 8; }
    float Rand01(uint32_t& s) { return (NextRand(s) & 0xFFFF) / 65535.0f; }

    bool Contains(const uint32_t* ids, uint32_t n, uint32_t id)
    {
        for (uint32_t i = 0; i < n; ++i) if (ids[i] == id) return true;
        return false;
    }
}

TEST(HeightfieldCull, CornerCameraLookingAlongFieldCullsFarSide)
{
    auto tp = MakeTable(157.0f, 112.0f);
    ASSERT_NE(nullptr, tp);
    const HeightfieldChunkTable& tbl = *tp;
    ASSERT_EQ(20u, tbl.chunkCount);
    // Low over the top-left corner, looking down the field to the +x side with a narrow fov.
    Dia::Graphics3D::Camera3D cam;
    cam.SetView(Dia::Maths::Vector3D(-5.0f, 5.0f, -3.0f), Dia::Maths::Vector3D(60.0f, 5.0f, 0.0f), Dia::Maths::Vector3D(0.0f, 0.0f, -1.0f));
    cam.SetPerspective(Dia::Maths::Angle::FromDegrees(30.0f), 1.0f, 0.1f, 500.0f);
    uint32_t ids[kMaxHeightfieldChunks]; uint32_t n = 99;
    CullChunks(tbl, cam.projection * cam.view, 4.0f, 1.0f, ids, n);
    EXPECT_GT(n, 0u);
    EXPECT_LT(n, tbl.chunkCount);
    EXPECT_TRUE(Contains(ids, n, 0));                       // chunk at the camera
    // Far side rows (chunksY - 1) are behind the narrow view: no chunk of the last row.
    for (uint32_t cx = 0; cx < tbl.chunksX; ++cx)
        EXPECT_FALSE(Contains(ids, n, (tbl.chunksY - 1) * tbl.chunksX + cx));
}

TEST(HeightfieldCull, CameraLookingAwayYieldsZero)
{
    auto tp = MakeTable(157.0f, 112.0f);
    ASSERT_NE(nullptr, tp);
    const HeightfieldChunkTable& tbl = *tp;
    Dia::Graphics3D::Camera3D cam;
    cam.SetView(Dia::Maths::Vector3D(-50.0f, 50.0f, -10.0f), Dia::Maths::Vector3D(-200.0f, 50.0f, -10.0f), Dia::Maths::Vector3D(0.0f, 0.0f, -1.0f));
    cam.SetPerspective(Dia::Maths::Angle::FromDegrees(60.0f), 1.5f, 0.1f, 1000.0f);
    uint32_t ids[kMaxHeightfieldChunks]; uint32_t n = 99;
    CullChunks(tbl, cam.projection * cam.view, 4.0f, 1.0f, ids, n);
    EXPECT_EQ(0u, n);
}

TEST(HeightfieldCull, CameraSeeingEverythingYieldsAllChunks)
{
    auto tp = MakeTable(157.0f, 112.0f);
    ASSERT_NE(nullptr, tp);
    const HeightfieldChunkTable& tbl = *tp;
    Dia::Graphics3D::Camera3D cam;
    cam.SetView(Dia::Maths::Vector3D(78.0f, 56.0f, -600.0f), Dia::Maths::Vector3D(78.0f, 56.0f, 0.0f), Dia::Maths::Vector3D(0.0f, -1.0f, 0.0f));
    cam.SetPerspective(Dia::Maths::Angle::FromDegrees(60.0f), 1.4f, 0.1f, 2000.0f);
    uint32_t ids[kMaxHeightfieldChunks]; uint32_t n = 0;
    CullChunks(tbl, cam.projection * cam.view, 4.0f, 1.0f, ids, n);
    EXPECT_EQ(tbl.chunkCount, n);
}

TEST(HeightfieldCull, NullOutputAndEmptyMeshAreHandled)
{
    HeightfieldMesh mesh;   // nothing built
    Dia::Graphics3D::Camera3D cam;
    uint32_t ids[4]; uint32_t n = 7;
    mesh.Cull(cam, 1.0f, ids, n);
    EXPECT_EQ(0u, n);
    auto tp = MakeTable(157.0f, 112.0f);
    ASSERT_NE(nullptr, tp);
    n = 7;
    CullChunks(*tp, cam.projection * cam.view, 1.0f, 1.0f, nullptr, n);
    EXPECT_EQ(0u, n);
}

TEST(HeightfieldCull, NeverDropsAChunkWithAVisibleVertexAtMaxHeight)
{
    auto tp = MakeTable(157.0f, 112.0f);
    ASSERT_NE(nullptr, tp);
    const HeightfieldChunkTable& t = *tp;
    const HeightfieldChunkTable& tbl = t;
    uint32_t seed = 12345u;
    uint32_t ids[kMaxHeightfieldChunks];
    uint32_t partialCases = 0;
    for (int iter = 0; iter < 400; ++iter)
    {
        const float hs = 0.5f + Rand01(seed) * 40.0f;
        const Dia::Maths::Vector3D eye(-100.0f + Rand01(seed) * 360.0f, -100.0f + Rand01(seed) * 310.0f, -(5.0f + Rand01(seed) * 200.0f));
        const Dia::Maths::Vector3D tgt(Rand01(seed) * 157.0f, Rand01(seed) * 112.0f, -Rand01(seed) * hs);
        Dia::Graphics3D::Camera3D cam;
        cam.SetView(eye, tgt, Dia::Maths::Vector3D(0.0f, 0.0f, -1.0f));
        cam.SetPerspective(Dia::Maths::Angle::FromDegrees(20.0f + Rand01(seed) * 70.0f), 0.8f + Rand01(seed), 0.5f, 100.0f + Rand01(seed) * 900.0f);
        uint32_t n = 0;
        CullChunks(t, cam.projection * cam.view, hs, 1.0f, ids, n);
        if (n > 0 && n < tbl.chunkCount) ++partialCases;
        for (uint32_t id = 0; id < t.chunkCount; ++id)
        {
            const HeightfieldChunk& c = t.chunks[id];
            bool anyVisible = false;
            for (uint32_t j = 0; j < c.ny && !anyVisible; ++j)
                for (uint32_t i = 0; i < c.nx && !anyVisible; ++i)
                {
                    float x, y; t.VertexPosition(c, i, j, x, y);
                    anyVisible = InsideClip(cam, x, y, -hs) || InsideClip(cam, x, y, 0.0f) || InsideClip(cam, x, y, -0.5f * hs);
                }
            if (anyVisible) EXPECT_TRUE(Contains(ids, n, id)) << "iter " << iter << " chunk " << id << " n=" << n << " hs=" << hs << " eye=" << eye.x << "," << eye.y << "," << eye.z << " rect=" << c.minX << "," << c.minY << "," << c.maxX << "," << c.maxY;
        }
    }
    EXPECT_GT(partialCases, 20u);   // the oracle actually exercised real culling
}

// ---- Metrics publishing (AC 9) ----------------------------------------------------------

TEST(HeightfieldMetrics, PublishHeightfieldMetricsNullGaugeIsHandled)
{
    // No crash when gauge is null.
    PublishHeightfieldMetrics(nullptr, 42u);
}

TEST(HeightfieldMetrics, PublishHeightfieldMetricsRecordsChunkCount)
{
    Dia::Observation::Metric::Gauge g;
    PublishHeightfieldMetrics(&g, 7u);
    EXPECT_DOUBLE_EQ(7.0, g.Value());

    PublishHeightfieldMetrics(&g, 0u);
    EXPECT_DOUBLE_EQ(0.0, g.Value());

    PublishHeightfieldMetrics(&g, 1024u);
    EXPECT_DOUBLE_EQ(1024.0, g.Value());
}

TEST(HeightfieldMetrics, SetMetricsOnHeightfieldMeshAcceptsGaugePointer)
{
    HeightfieldMesh mesh;
    Dia::Observation::Metric::Gauge g;
    mesh.SetMetrics(&g);
    // Test the setter accepts the pointer without crashing.
    mesh.SetMetrics(nullptr);  // Clear it
    mesh.SetMetrics(&g);       // Set it again
}
