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

#include <DiaMaths/Matrix/Matrix44.h>
#include <DiaMaths/Vector/Vector3D.h>

#include <cstdint>

namespace Dia { namespace Bgfx { class ShaderProgram; } }
namespace Dia { namespace Graphics3D { struct Camera3D; } }
namespace Dia { namespace Observation { namespace Metric { class Gauge; } } }

namespace Dia
{
    namespace Bgfx3D
    {
        class RenderPipeline;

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
        // MUST stay in step with the heightfield.sh vertex sampling (Shaders/3d/heightfield.sh).
        float HeightAt(const float* heights, uint32_t texW, uint32_t texH, float texelsPerUnit, float x, float y);

        // ---- Displacement CPU reference (mirrors heightfield.sh; unit tested) -----------

        // Displaced z of a vertex: -heightScale * height (negative z is up, see the axis convention).
        float DisplacedHeight(float heightScale, float height);

        struct HeightfieldPoint
        {
            float x = 0.0f;
            float y = 0.0f;
            float z = 0.0f;
        };

        // The vertex shader's output position for the vertex at world (x, y):
        // (x, y, DisplacedHeight(heightScale, HeightAt(...))).
        HeightfieldPoint DisplacedPosition(const float* heights, uint32_t texW, uint32_t texH, float texelsPerUnit,
                                           float heightScale, float x, float y);

        // Unit surface normal facing up (-Z) from central differences one texel either side of
        // (x, y), as heightfield.sh computes it: normalize(-s * dh/dx, -s * dh/dy, -1). Matches the
        // shader at least one texel inside the field border (the GPU clamps to the edge texel, HeightAt
        // returns 0 outside). out[3] is (0, 0, -1) for invalid input.
        void DisplacedNormal(const float* heights, uint32_t texW, uint32_t texH, float texelsPerUnit,
                             float heightScale, float x, float y, float out[3]);

        // ---- Picking (CPU) ------------------------------------------------------------------

        // A world-space ray (heightfield axis convention). dir need not be normalised. Build it with
        // Dia::Camera3D::ViewportTransform3D::ScreenToWorldRay (DiaBgfx3D does not depend on DiaCamera3D;
        // DiaMaths has no ray type).
        struct HeightfieldRay
        {
            Dia::Maths::Vector3D origin;
            Dia::Maths::Vector3D dir;
        };

        // First intersection of a ray with the displaced surface z = -heightScale * HeightAt(x, y).
        // The ray is clipped to the field box [0, texW/tpu] x [0, texH/tpu] x [-heightScale, 0] (heights are
        // assumed normalised to <= 1, as CullChunks does), marched in steps of one texel, then the crossing
        // is refined by bisection. `hit` is the surface point (x, y, -h). `maxDistance` is world units along
        // the ray. False, with `hit` untouched, for a miss, a ray pointing away, null heights, zero sizes,
        // a non-positive/non-finite scale, or a zero/non-finite direction. A ray whose origin is already on
        // or below the surface (inside the field rect, or at z > 0) returns false; a ray that enters the
        // field box through a side face already below the surface hits at the entry point (the field edge).
        bool RayHitHeightfield(const HeightfieldRay& ray, const float* heights, uint32_t texW, uint32_t texH,
                               float texelsPerUnit, float heightScale, Dia::Maths::Vector3D& hit,
                               float maxDistance = 10000.0f);

        // ---- Material and uniforms -------------------------------------------------------

        // What Draw needs from a material. The spec's `Material` has no existing type to map to
        // (MaterialDescriptor targets the mesh pass and its u_model/vertex layout), so this is the
        // heightfield's own. program == nullptr uses the built-in flat-lit pair (vs/fs_heightfield),
        // coloured by the fields below. A consumer program must include heightfield.sh in its vertex
        // shader and use the same uniform names; the fields below are then ignored by Draw except as
        // far as the consumer's shader reads the same uniforms.
        struct HeightfieldMaterial
        {
            Dia::Bgfx::ShaderProgram* program = nullptr;     // not owned
            float baseColour[4] = { 0.62f, 0.68f, 0.52f, 1.0f };
            // Direction TOWARD the light (not normalised; a zero vector means straight up). -Z is up, so
            // a negative z component lights the up face.
            float lightDir[3] = { 0.4f, -0.3f, -0.85f };
            float ambient = 0.35f;                           // flat-lit: ambient + diffuse * max(n . l, 0)
            float diffuse = 0.65f;
        };

        // The height texture the vertex shader reads (consumer owned; R32F or any format whose
        // .r is the height). texelsPerUnit and the size make the sampling match HeightAt exactly.
        struct HeightfieldHeightSource
        {
            uint16_t textureIdx = 0xFFFF;   // bgfx::TextureHandle idx; 0xFFFF = none
            uint32_t texW = 0;
            uint32_t texH = 0;
            float    texelsPerUnit = 0.0f;
            bool IsValid() const { return textureIdx != 0xFFFF && texW != 0 && texH != 0 && texelsPerUnit > 0.0f; }
        };

        // The vec4 uniforms of the heightfield shaders (layout documented in heightfield.sh).
        struct HeightfieldUniformBlock
        {
            float params[4];   // heightScale, texelsPerUnit, texW, texH
            float chunk[4];    // chunk origin x, y, extent x, y
            float base[4];     // rgba
            float light[4];    // normalised direction toward the light xyz, ambient
            float shade[4];    // diffuse, 0, 0, 0
            float flat[4];     // skirt mode: x = 1 -> the vertex shader skips the height texture and emits z = flat.y
                               // (= -skirtHeight) with an up normal; 0 = sampled (terrain chunks)
        };

        // Packs one chunk's draw uniforms. The origin is gridX / gridY * step, extent from the table.
        HeightfieldUniformBlock BuildHeightfieldUniforms(const HeightfieldChunkTable& table, const HeightfieldChunk& chunk,
                                                         const HeightfieldHeightSource& source, float heightScale,
                                                         const HeightfieldMaterial& material);

        // ---- Horizon skirt (CPU) ------------------------------------------------------------
        //
        // An optional flat frame around the heightfield rectangle so a tilted camera never sees the void
        // beyond the field: the outer rectangle [-margin, extent + margin]^2 minus the field rectangle
        // [0, extent], 4 quads = 8 triangles over 8 vertices. The inner edge lies exactly on the field
        // edge (the field's last row/column is clamped to the extent), so there is no gap in plan view.
        //
        // The skirt is FLAT: it sits at ONE base height, HeightfieldMesh::SetSkirtHeight (world units,
        // default 0, e.g. sea level), set per frame like the height scale. It is deliberately NOT displaced
        // by the height texture's edge values (no clamp-to-edge extrusion): where the field edge is not at
        // the base height the skirt and the terrain meet at the field edge with a vertical step, which a
        // consumer hides with its own edge treatment or by keeping edge heights at the base height.
        // It is drawn with the consumer's material (the default material when none) in the same opaque
        // view, as ONE extra submit that does not count in the chunk count.

        struct HeightfieldSkirtGeometry
        {
            float    positions[8][2];   // world xy: 0..3 outer corners, 4..7 field corners
            uint16_t indices[24];
            uint32_t vertexCount = 0;
            uint32_t indexCount = 0;
        };

        // True when params.skirt is set and skirtMargin is positive and finite.
        bool HeightfieldSkirtEnabled(const HeightfieldParams& params);

        // Builds the frame (triangles wound like the chunk indices: the -Z face is front-facing). False
        // with an empty `out` for margin <= 0, a non-finite margin or an invalid extent.
        bool BuildHeightfieldSkirt(const HeightfieldExtent& extent, float margin, HeightfieldSkirtGeometry& out);

        // Draw uniforms of the skirt: the vertices are world positions (chunk origin 0, extent clamp
        // disabled), flat at z = -skirtHeight.
        HeightfieldUniformBlock BuildHeightfieldSkirtUniforms(const HeightfieldChunkTable& table, const HeightfieldHeightSource& source,
                                                              float heightScale, const HeightfieldMaterial& material, float skirtHeight);

        // ---- Draw argument handling (CPU) --------------------------------------------------

        // Writes the Draw's chunk count to the gauge (either may be null). Pure CPU, unit tested.
        void PublishHeightfieldMetrics(Dia::Observation::Metric::Gauge* chunksDrawn, uint32_t chunkCount);

        enum class HeightfieldDrawCheck : uint8_t
        {
            Ok,
            Empty,          // count == 0: a no-op, not an error
            NullIds,        // count > 0 with a null id array
            InvalidChunk    // an id >= table.chunkCount
        };
        HeightfieldDrawCheck CheckHeightfieldDraw(const HeightfieldChunkTable& table, const uint32_t* chunkIds, uint32_t count);

        // ---- Frustum culling (CPU) ----------------------------------------------------------
        //
        // Writes the ids of the chunks whose AABB intersects the frustum of `viewProj` (projection * view,
        // column-vector convention as Camera3D: clip = P * V * p; OpenGL-style clip volume, -w <= x,y,z <= w,
        // which is the conservative superset of the bgfx [0, w] depth range) to `outIds` (room for
        // table.chunkCount entries) and the number written to `count` (0 for a null array or empty table).
        // Chunk AABB: the chunk's world xy rect, z from -heightScale * maxNormalisedHeight up to 0 (negative z
        // is up; heights are assumed normalised to [0, 1] unless the caller passes a tighter max). The test
        // is conservative: it may keep a chunk that is just outside, never drops a visible one.
        void CullChunks(const HeightfieldChunkTable& table, const Dia::Maths::Matrix44& viewProj, float heightScale,
                        float maxNormalisedHeight, uint32_t* outIds, uint32_t& count);

        constexpr uint16_t kHeightfieldViewSkip = 0xFFFF;
        // The pipeline's `opaque` layer view, or kHeightfieldViewSkip when it has none.
        uint16_t HeightfieldViewForPipeline(const RenderPipeline& pipeline);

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

            // Render thread, after bgfx::init: loads the built-in flat-lit programs
            // <root>/<backend>/3d/vs_heightfield.bin + fs_heightfield.bin and creates the uniforms.
            // Logs on channel BGFX and returns false on failure (Draw then draws nothing).
            // Canvas3D::InitHeightfieldMesh supplies the canvas's root and backend.
            bool InitGpu(const char* cookedShaderRoot, const char* backendSubdir);
            bool IsGpuReady() const { return mGpuReady; }

            // Releases the buffers, the built-in programs and the uniforms.
            void Shutdown();

            // The consumer's height texture and the per-frame height scale (world units per height
            // unit; a camera can ease it with zoom). Stores state only.
            void SetHeightSource(const HeightfieldHeightSource& source) { mSource = source; }
            void SetHeightScale(float heightScale) { mHeightScale = heightScale; }
            float HeightScale() const { return mHeightScale; }

            // The bgfx view Draw submits into: HeightfieldViewForPipeline(canvas.GetRenderPipeline()),
            // the opaque layer. The camera is the opaque view's (Canvas3D sets it from the frame's camera).
            void SetView(uint16_t viewId) { mViewId = viewId; }

            // One submit per chunk id. Returns the number of chunks submitted. count == 0 is a no-op;
            // a null array with count > 0 or any id >= ChunkCount() rejects the whole call (warning on
            // channel BGFX, RejectedDrawCount() incremented, nothing drawn). Also draws nothing, with one
            // warning, when the GPU is not ready, no built mesh / valid height source / view is set.
            // The horizon skirt is submitted once more (not counted in the return value; LastSkirtDrawn())
            // when drawSkirt is true and the build had params.skirt with a positive margin; with the same
            // material program. count == 0 still draws the skirt (a fully culled field keeps its horizon).
            uint32_t Draw(const uint32_t* chunkIds, uint32_t count, const HeightfieldMaterial& material, bool drawSkirt);
            uint32_t RejectedDrawCount() const { return mRejectedDraws; }
            uint32_t LastChunksDrawn() const { return mLastChunksDrawn; }
            bool     LastSkirtDrawn() const { return mLastSkirtDrawn; }

            // World height of the flat skirt (sea level), default 0. Stores state only.
            void  SetSkirtHeight(float worldHeight) { mSkirtHeight = worldHeight; }
            float SkirtHeight() const { return mSkirtHeight; }
            bool  HasSkirt() const { return mSkirtVertexHandle != 0xFFFF && mSkirtIndexHandle != 0xFFFF; }

            // Ids of the chunks whose AABB intersects the camera frustum (see CullChunks). outChunkIds must
            // hold ChunkCount() entries. maxNormalisedHeight (default 1) is the tallest height in the texture;
            // pass a tighter value to cull more.
            void Cull(const Dia::Graphics3D::Camera3D& camera, float heightScale, uint32_t* outChunkIds, uint32_t& count,
                      float maxNormalisedHeight = 1.0f) const;

            uint32_t ChunkCount() const { return mTable.chunkCount; }
            const HeightfieldChunkTable& Table() const { return mTable; }
            bool HasGpuBuffers() const { return mVertexHandle != 0xFFFF && mIndexHandle != 0xFFFF; }

            // Observability (AC 9): gauge bgfx3d.heightfield_chunks_drawn (chunks drawn by the last Draw).
            // The application registers it and passes it in (same pattern as Canvas3D::SetMetrics); null disables.
            // Draw publishes after every call, including early-outs (then 0).
            void SetMetrics(Dia::Observation::Metric::Gauge* chunksDrawn)
            {
                mMetricChunksDrawn = chunksDrawn;
            }

        private:
            void ReleaseBuffers();

            HeightfieldChunkTable mTable;
            uint16_t mVertexHandle = 0xFFFF;  // bgfx::VertexBufferHandle idx
            uint16_t mIndexHandle = 0xFFFF;   // bgfx::IndexBufferHandle idx
            uint32_t mShapeIndexStart[kHeightfieldShapeCount] = {};
            uint32_t mShapeIndexCount[kHeightfieldShapeCount] = {};

            bool     mGpuReady = false;
            uint16_t mUniform[6] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };    // params, chunk, base, light, shade, flat (bgfx uniform idx)
            uint16_t mSkirtVertexHandle = 0xFFFF;
            uint16_t mSkirtIndexHandle = 0xFFFF;
            uint32_t mSkirtIndexCount = 0;
            float    mSkirtHeight = 0.0f;
            bool     mLastSkirtDrawn = false;
            uint16_t mSampler = 0xFFFF;
            Dia::Bgfx::ShaderProgram* mProgram = nullptr;   // owned built-in flat-lit program
            HeightfieldHeightSource mSource;
            float    mHeightScale = 1.0f;
            uint16_t mViewId = kHeightfieldViewSkip;
            uint32_t mRejectedDraws = 0;
            uint32_t mLastChunksDrawn = 0;
            bool     mWarnedNotReady = false;

            Dia::Observation::Metric::Gauge* mMetricChunksDrawn = nullptr;
        };
    } // namespace Bgfx3D
} // namespace Dia
