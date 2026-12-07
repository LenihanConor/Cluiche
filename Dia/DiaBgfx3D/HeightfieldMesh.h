////////////////////////////////////////////////////////////////////////////////
// Filename: HeightfieldMesh.h
//
// Chunked heightfield grid (Feature E). Two layers:
//  1. Pure CPU part (no GPU, unit tested): HeightfieldChunkTable (chunk grid origins, vertex
//     counts, world rects, index counts) and BuildHeightfieldIndices.
//  2. HeightfieldMesh: thin bgfx wrapper owning ONE static vertex buffer (the full
//     chunkVerts x chunkVerts grid, float2 per vertex = local (x, y) in world units from the
//     chunk's own origin) and ONE static 16-bit index buffer holding up to four shape ranges
//     (full, partial-x, partial-y, partial-xy; a partial chunk indexes a sub-grid of the
//     shared vertex buffer). The chunk origin is passed per draw as a uniform; the vertex
//     shader adds it and clamps to the extent, so the last row/column lands exactly on the
//     extent when it is not a multiple of the grid spacing.
//
// AXIS CONVENTION (ODQ 2, pinned by TestHeightfieldMesh.cpp, inherited from the research
// prototype lookdev/js/shaders.js GROUND_VS): the world is Y-DOWN with NEGATIVE Z UP.
//   - The grid lies in the X/Y plane at z = 0, x to the right, y towards the viewer on a
//     north-up map (y grows "south").
//   - Height h displaces along -Z: the vertex shader emits position = (x, y, -h * heightScale).
//   - A Camera3D for this world uses SetView(eye, target, up = (0, 0, -1)) for a tilted view
//     (or up = (0, -1, 0) when looking straight down so +x is screen right, +y screen down).
//     Camera3D is right-handed; with these ups a raised point projects higher on screen and
//     a larger y projects lower. Triangles are wound so the upward (-Z) face is front-facing.
//   Picking and the Hex lookup consume this convention: a ray hit is (x, y, -h).
//
// Grid: vertex (i, j) is at world (min(i * step, extentX), min(j * step, extentY)) where
// step = 1 / vertsPerUnit and the grid has ceil(extent * vertsPerUnit) + 1 vertices per axis.
// Adjacent chunks share their border row/column of vertices. Edge chunks may be partial.
//
// Build requires an initialised bgfx. BuildHeightfieldChunkTable does not touch bgfx.
// No bgfx types here (RB-006); no STL (PD-004); no singletons.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstdint>

namespace Dia
{
    namespace Bgfx3D
    {
        struct HeightfieldParams
        {
            uint32_t chunkVerts = 128;
            float    vertsPerUnit = 4.0f;
            float    skirtMargin = 400.0f;
            bool     skirt = true;
        };

        struct HeightfieldExtent
        {
            float extentX;
            float extentY;
        };

        constexpr uint32_t kHeightfieldMinChunkVerts = 2;
        constexpr uint32_t kHeightfieldMaxChunkVerts = 255;   // 255 * 255 = 65,025 <= 65,535
        constexpr uint32_t kMaxHeightfieldChunks = 1024;
        constexpr uint32_t kHeightfieldShapeCount = 4;        // bit0: partial in x, bit1: partial in y

        struct HeightfieldChunk
        {
            uint32_t gridX = 0;      // global vertex index of the chunk's first column
            uint32_t gridY = 0;      // global vertex index of the chunk's first row
            uint32_t nx = 0;         // vertices across (2..chunkVerts)
            uint32_t ny = 0;         // vertices down
            uint32_t shape = 0;      // 0 full, 1 partial-x, 2 partial-y, 3 partial both
            uint32_t indexCount = 0;
            float    minX = 0.0f;    // world rect covered by the chunk (clamped to the extent)
            float    minY = 0.0f;
            float    maxX = 0.0f;
            float    maxY = 0.0f;

            uint32_t VertexCount() const { return nx * ny; }
        };

        struct HeightfieldChunkTable
        {
            HeightfieldChunk chunks[kMaxHeightfieldChunks];
            uint32_t chunkCount = 0;
            uint32_t chunksX = 0;
            uint32_t chunksY = 0;
            uint32_t gridVertsX = 0;   // total vertices across the whole field
            uint32_t gridVertsY = 0;
            uint32_t chunkVerts = 0;
            float    step = 0.0f;      // grid spacing = 1 / vertsPerUnit
            float    extentX = 0.0f;
            float    extentY = 0.0f;

            // World position of vertex (i, j) of a chunk (what the vertex shader computes).
            void VertexPosition(const HeightfieldChunk& c, uint32_t i, uint32_t j, float& x, float& y) const;
        };

        // True when the params/extent are valid (chunkVerts 2..255, vertsPerUnit > 0, positive
        // finite extent).
        bool IsValidHeightfield(const HeightfieldExtent& extent, const HeightfieldParams& params);

        // Fills the table. False (table untouched) for invalid input or more than
        // kMaxHeightfieldChunks chunks.
        bool BuildHeightfieldChunkTable(const HeightfieldExtent& extent, const HeightfieldParams& params,
                                        HeightfieldChunkTable& out);

        // Index count of an nx x ny vertex grid: (nx - 1) * (ny - 1) * 6.
        uint32_t HeightfieldIndexCount(uint32_t nx, uint32_t ny);

        // Writes the triangle list for an nx x ny sub-grid of a grid with `stride` vertices per
        // row. Returns indices written, 0 when it would exceed `capacity` or the grid is invalid.
        // Winding: the -Z (up) face is front-facing (see axis convention).
        uint32_t BuildHeightfieldIndices(uint32_t nx, uint32_t ny, uint32_t stride, uint16_t* out, uint32_t capacity);

        // CPU reference for the GPU displacement (picking, Hex lookup, tests). Bilinear sample of
        // a row-major texW x texH height array (heights[j * texW + i]) with texel centres at
        // (i + 0.5) / texelsPerUnit world units; clamp-to-edge inside the half-texel border.
        // Returns 0 outside [0, texW / texelsPerUnit) x [0, texH / texelsPerUnit) and for
        // null/empty/non-positive-scale/non-finite input.
        // MUST stay in step with the (future) heightfield.sh vertex sampling.
        float HeightAt(const float* heights, uint32_t texW, uint32_t texH, float texelsPerUnit, float x, float y);

        class HeightfieldMesh
        {
        public:
            HeightfieldMesh() = default;
            ~HeightfieldMesh() { Shutdown(); }
            HeightfieldMesh(const HeightfieldMesh&) = delete;
            HeightfieldMesh& operator=(const HeightfieldMesh&) = delete;

            // Builds the chunk table and the shared GPU buffers (bgfx must be initialised).
            // False on invalid input or GPU failure; the previous build is then kept.
            bool Build(const HeightfieldExtent& extent, const HeightfieldParams& params);
            void Shutdown();

            uint32_t ChunkCount() const { return mTable.chunkCount; }
            const HeightfieldChunkTable& Table() const { return mTable; }
            bool HasGpuBuffers() const { return mVertexHandle != 0xFFFF && mIndexHandle != 0xFFFF; }

        private:
            HeightfieldChunkTable mTable;
            uint16_t mVertexHandle = 0xFFFF;  // bgfx::VertexBufferHandle idx
            uint16_t mIndexHandle = 0xFFFF;   // bgfx::IndexBufferHandle idx
            uint32_t mShapeIndexStart[kHeightfieldShapeCount] = {};
            uint32_t mShapeIndexCount[kHeightfieldShapeCount] = {};
        };
    } // namespace Bgfx3D
} // namespace Dia
