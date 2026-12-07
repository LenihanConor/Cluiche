////////////////////////////////////////////////////////////////////////////////
// Filename: HeightfieldMesh.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/HeightfieldMesh.h"

#include "DiaBgfx3D/RenderPipeline.h"

#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaObservation/Log/DiaLog.h>
#include <bgfx/bgfx.h>

#include <cmath>

namespace Dia
{
    namespace Bgfx3D
    {
        constexpr uint16_t kInvalidHandle = 0xFFFF;

        // ---- Pure CPU part --------------------------------------------------------------

        bool IsValidHeightfield(const HeightfieldExtent& extent, const HeightfieldParams& params)
        {
            if (params.chunkVerts < kHeightfieldMinChunkVerts || params.chunkVerts > kHeightfieldMaxChunkVerts) return false;
            if (!(params.vertsPerUnit > 0.0f) || !std::isfinite(params.vertsPerUnit)) return false;
            if (!(extent.extentX > 0.0f) || !(extent.extentY > 0.0f)) return false;
            if (!std::isfinite(extent.extentX) || !std::isfinite(extent.extentY)) return false;
            return true;
        }

        void HeightfieldChunkTable::VertexPosition(const HeightfieldChunk& c, uint32_t i, uint32_t j, float& x, float& y) const
        {
            const float px = static_cast<float>(c.gridX + i) * step;
            const float py = static_cast<float>(c.gridY + j) * step;
            x = px < extentX ? px : extentX;
            y = py < extentY ? py : extentY;
        }

        uint32_t HeightfieldIndexCount(uint32_t nx, uint32_t ny)
        {
            if (nx < 2 || ny < 2) return 0;
            return (nx - 1) * (ny - 1) * 6;
        }

        uint32_t BuildHeightfieldIndices(uint32_t nx, uint32_t ny, uint32_t stride, uint16_t* out, uint32_t capacity)
        {
            const uint32_t count = HeightfieldIndexCount(nx, ny);
            if (count == 0 || out == nullptr || count > capacity || nx > stride) return 0;
            if (stride * ny > 65536u) return 0;
            uint32_t o = 0;
            for (uint32_t j = 0; j < ny - 1; ++j)
            {
                for (uint32_t i = 0; i < nx - 1; ++i)
                {
                    const uint32_t a = j * stride + i;
                    const uint32_t b = a + 1;
                    const uint32_t c = a + stride;
                    const uint32_t d = c + 1;
                    out[o++] = static_cast<uint16_t>(a); out[o++] = static_cast<uint16_t>(c); out[o++] = static_cast<uint16_t>(b);
                    out[o++] = static_cast<uint16_t>(b); out[o++] = static_cast<uint16_t>(c); out[o++] = static_cast<uint16_t>(d);
                }
            }
            return o;
        }

        bool BuildHeightfieldChunkTable(const HeightfieldExtent& extent, const HeightfieldParams& params,
                                        HeightfieldChunkTable& out)
        {
            if (!IsValidHeightfield(extent, params)) return false;

            const double step = 1.0 / static_cast<double>(params.vertsPerUnit);
            const double cellsXd = std::ceil(static_cast<double>(extent.extentX) * params.vertsPerUnit);
            const double cellsYd = std::ceil(static_cast<double>(extent.extentY) * params.vertsPerUnit);
            if (cellsXd > 1.0e7 || cellsYd > 1.0e7) return false;
            const uint32_t cellsX = static_cast<uint32_t>(cellsXd) < 1u ? 1u : static_cast<uint32_t>(cellsXd);
            const uint32_t cellsY = static_cast<uint32_t>(cellsYd) < 1u ? 1u : static_cast<uint32_t>(cellsYd);
            const uint32_t span = params.chunkVerts - 1; // cells per full chunk
            const uint32_t chunksX = (cellsX + span - 1) / span;
            const uint32_t chunksY = (cellsY + span - 1) / span;
            if (static_cast<uint64_t>(chunksX) * chunksY > kMaxHeightfieldChunks) return false;

            HeightfieldChunkTable t;
            t.chunksX = chunksX;
            t.chunksY = chunksY;
            t.gridVertsX = cellsX + 1;
            t.gridVertsY = cellsY + 1;
            t.chunkVerts = params.chunkVerts;
            t.step = static_cast<float>(step);
            t.extentX = extent.extentX;
            t.extentY = extent.extentY;

            for (uint32_t cy = 0; cy < chunksY; ++cy)
            {
                for (uint32_t cx = 0; cx < chunksX; ++cx)
                {
                    HeightfieldChunk& c = t.chunks[t.chunkCount++];
                    c.gridX = cx * span;
                    c.gridY = cy * span;
                    uint32_t nx = t.gridVertsX - c.gridX;
                    uint32_t ny = t.gridVertsY - c.gridY;
                    if (nx > params.chunkVerts) nx = params.chunkVerts;
                    if (ny > params.chunkVerts) ny = params.chunkVerts;
                    c.nx = nx;
                    c.ny = ny;
                    c.shape = (nx < params.chunkVerts ? 1u : 0u) | (ny < params.chunkVerts ? 2u : 0u);
                    c.indexCount = HeightfieldIndexCount(nx, ny);
                    t.VertexPosition(c, 0, 0, c.minX, c.minY);
                    t.VertexPosition(c, nx - 1, ny - 1, c.maxX, c.maxY);
                }
            }
            out = t;
            return true;
        }

        // ---- GPU part (needs an initialised bgfx; compile-checked only) -----------------

        bool HeightfieldMesh::Build(const HeightfieldExtent& extent, const HeightfieldParams& params)
        {
            HeightfieldChunkTable table;
            if (!BuildHeightfieldChunkTable(extent, params, table))
            {
                DIA_LOG_WARNING("BGFX", "HeightfieldMesh::Build: invalid params or extent (%.2f x %.2f, chunkVerts %u, vertsPerUnit %.3f)",
                                extent.extentX, extent.extentY, params.chunkVerts, params.vertsPerUnit);
                return false;
            }

            const uint32_t cv = params.chunkVerts;
            const uint32_t vertCount = cv * cv;
            const bgfx::Memory* vmem = bgfx::alloc(vertCount * 2 * sizeof(float));
            float* v = reinterpret_cast<float*>(vmem->data);
            for (uint32_t j = 0; j < cv; ++j)
            {
                for (uint32_t i = 0; i < cv; ++i)
                {
                    v[(j * cv + i) * 2] = static_cast<float>(i) * table.step;
                    v[(j * cv + i) * 2 + 1] = static_cast<float>(j) * table.step;
                }
            }

            // Shape ranges present in this table, packed into one index buffer.
            bool present[kHeightfieldShapeCount] = {};
            uint32_t shapeNx[kHeightfieldShapeCount] = {};
            uint32_t shapeNy[kHeightfieldShapeCount] = {};
            for (uint32_t k = 0; k < table.chunkCount; ++k)
            {
                const HeightfieldChunk& c = table.chunks[k];
                present[c.shape] = true;
                shapeNx[c.shape] = c.nx;
                shapeNy[c.shape] = c.ny;
            }
            uint32_t starts[kHeightfieldShapeCount] = {};
            uint32_t counts[kHeightfieldShapeCount] = {};
            uint32_t total = 0;
            for (uint32_t s = 0; s < kHeightfieldShapeCount; ++s)
            {
                if (!present[s]) continue;
                starts[s] = total;
                counts[s] = HeightfieldIndexCount(shapeNx[s], shapeNy[s]);
                total += counts[s];
            }
            const bgfx::Memory* imem = bgfx::alloc(total * sizeof(uint16_t));
            uint16_t* idx = reinterpret_cast<uint16_t*>(imem->data);
            for (uint32_t s = 0; s < kHeightfieldShapeCount; ++s)
            {
                if (!present[s]) continue;
                if (BuildHeightfieldIndices(shapeNx[s], shapeNy[s], cv, idx + starts[s], counts[s]) != counts[s])
                {
                    DIA_LOG_WARNING("BGFX", "HeightfieldMesh::Build: index generation failed for shape %u", s);
                    return false;
                }
            }

            bgfx::VertexLayout layout;
            layout.begin().add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float).end();
            const bgfx::VertexBufferHandle vb = bgfx::createVertexBuffer(vmem, layout);
            const bgfx::IndexBufferHandle ib = bgfx::createIndexBuffer(imem);
            if (!bgfx::isValid(vb) || !bgfx::isValid(ib))
            {
                if (bgfx::isValid(vb)) bgfx::destroy(vb);
                if (bgfx::isValid(ib)) bgfx::destroy(ib);
                DIA_LOG_WARNING("BGFX", "HeightfieldMesh::Build: GPU buffer creation failed; keeping the previous build");
                return false;
            }

            ReleaseBuffers();
            mTable = table;
            mVertexHandle = vb.idx;
            mIndexHandle = ib.idx;
            for (uint32_t s = 0; s < kHeightfieldShapeCount; ++s)
            {
                mShapeIndexStart[s] = starts[s];
                mShapeIndexCount[s] = counts[s];
            }
            return true;
        }

        bool HeightfieldMesh::InitGpu(const char* cookedShaderRoot, const char* backendSubdir)
        {
            if (mGpuReady) return true;
            if (cookedShaderRoot == nullptr || backendSubdir == nullptr)
            {
                DIA_LOG_ERROR("BGFX", "HeightfieldMesh::InitGpu: null shader root or backend");
                return false;
            }
            Dia::Bgfx::ShaderProgram* program = new Dia::Bgfx::ShaderProgram();
            if (!program->LoadFromPath(cookedShaderRoot, backendSubdir, "3d/vs_heightfield.bin", "3d/fs_heightfield.bin"))
            {
                DIA_LOG_ERROR("BGFX", "HeightfieldMesh::InitGpu: failed to load the heightfield program from %s/%s", cookedShaderRoot, backendSubdir);
                delete program;
                return false;
            }
            mProgram = program;
            static const char* const kNames[5] = { "u_heightParams", "u_heightChunk", "u_heightBase", "u_heightLight", "u_heightShade" };
            for (int i = 0; i < 5; ++i)
                mUniform[i] = bgfx::createUniform(kNames[i], bgfx::UniformType::Vec4).idx;
            mSampler = bgfx::createUniform("s_heightMap", bgfx::UniformType::Sampler).idx;
            mGpuReady = true;
            mWarnedNotReady = false;
            return true;
        }

        void HeightfieldMesh::Shutdown()
        {
            ReleaseBuffers();
            if (mGpuReady)
            {
                for (uint16_t& u : mUniform)
                {
                    if (u != kInvalidHandle) bgfx::destroy(bgfx::UniformHandle{ u });
                    u = kInvalidHandle;
                }
                if (mSampler != kInvalidHandle) bgfx::destroy(bgfx::UniformHandle{ mSampler });
                mSampler = kInvalidHandle;
                mGpuReady = false;
            }
            delete mProgram;
            mProgram = nullptr;
        }

        uint32_t HeightfieldMesh::Draw(const uint32_t* chunkIds, uint32_t count, const HeightfieldMaterial& material, bool drawSkirt)
        {
            (void)drawSkirt;   // the skirt is a later task
            mLastChunksDrawn = 0;
            const HeightfieldDrawCheck check = CheckHeightfieldDraw(mTable, chunkIds, count);
            if (check == HeightfieldDrawCheck::Empty) return 0;
            if (check != HeightfieldDrawCheck::Ok)
            {
                ++mRejectedDraws;
                DIA_LOG_WARNING("BGFX", "HeightfieldMesh::Draw: rejected (%s, count %u, chunks %u); nothing drawn",
                    check == HeightfieldDrawCheck::NullIds ? "null chunk ids" : "chunk id out of range", count, mTable.chunkCount);
                return 0;
            }

            Dia::Bgfx::ShaderProgram* program = material.program != nullptr ? material.program : mProgram;
            if (!mGpuReady || !HasGpuBuffers() || program == nullptr || !mSource.IsValid() || mViewId == kHeightfieldViewSkip)
            {
                if (!mWarnedNotReady)
                {
                    mWarnedNotReady = true;
                    DIA_LOG_WARNING("BGFX", "HeightfieldMesh::Draw: not drawn (gpu %d, buffers %d, program %d, height source %d, view %d)",
                        mGpuReady ? 1 : 0, HasGpuBuffers() ? 1 : 0, program != nullptr ? 1 : 0, mSource.IsValid() ? 1 : 0,
                        mViewId != kHeightfieldViewSkip ? 1 : 0);
                }
                return 0;
            }
            mWarnedNotReady = false;

            const uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS;
            const uint32_t samplerFlags = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;   // linear filtering (bgfx default)
            for (uint32_t k = 0; k < count; ++k)
            {
                const HeightfieldChunk& c = mTable.chunks[chunkIds[k]];
                const HeightfieldUniformBlock u = BuildHeightfieldUniforms(mTable, c, mSource, mHeightScale, material);
                bgfx::setUniform(bgfx::UniformHandle{ mUniform[0] }, u.params);
                bgfx::setUniform(bgfx::UniformHandle{ mUniform[1] }, u.chunk);
                bgfx::setUniform(bgfx::UniformHandle{ mUniform[2] }, u.base);
                bgfx::setUniform(bgfx::UniformHandle{ mUniform[3] }, u.light);
                bgfx::setUniform(bgfx::UniformHandle{ mUniform[4] }, u.shade);
                bgfx::setTexture(0, bgfx::UniformHandle{ mSampler }, bgfx::TextureHandle{ mSource.textureIdx }, samplerFlags);
                bgfx::setVertexBuffer(0, bgfx::VertexBufferHandle{ mVertexHandle });
                bgfx::setIndexBuffer(bgfx::IndexBufferHandle{ mIndexHandle }, mShapeIndexStart[c.shape], c.indexCount);
                bgfx::setState(state);
                bgfx::submit(mViewId, bgfx::ProgramHandle{ program->GetProgramHandle() });
                ++mLastChunksDrawn;
            }
            return mLastChunksDrawn;
        }

        void HeightfieldMesh::ReleaseBuffers()
        {
            if (mVertexHandle != kInvalidHandle)
            {
                bgfx::VertexBufferHandle h = { mVertexHandle };
                bgfx::destroy(h);
                mVertexHandle = kInvalidHandle;
            }
            if (mIndexHandle != kInvalidHandle)
            {
                bgfx::IndexBufferHandle h = { mIndexHandle };
                bgfx::destroy(h);
                mIndexHandle = kInvalidHandle;
            }
            mTable = HeightfieldChunkTable();
            for (uint32_t s = 0; s < kHeightfieldShapeCount; ++s) { mShapeIndexStart[s] = 0; mShapeIndexCount[s] = 0; }
        }
        // Keep in step with the heightfield.sh displacement sampling (bilinear, texel centres at
        // (i + 0.5) / texelsPerUnit, clamp-to-edge sampler).
        float HeightAt(const float* heights, uint32_t texW, uint32_t texH, float texelsPerUnit, float x, float y)
        {
            if (heights == nullptr || texW == 0 || texH == 0 || !std::isfinite(texelsPerUnit) || texelsPerUnit <= 0.0f ||
                !std::isfinite(x) || !std::isfinite(y))
            {
                return 0.0f;
            }
            const float sx = x * texelsPerUnit;
            const float sy = y * texelsPerUnit;
            if (sx < 0.0f || sy < 0.0f || sx >= static_cast<float>(texW) || sy >= static_cast<float>(texH))
            {
                return 0.0f;
            }

            // Texel space: centres at integers.
            const float u = sx - 0.5f;
            const float v = sy - 0.5f;
            const float fu = std::floor(u);
            const float fv = std::floor(v);
            const float tx = u - fu;
            const float ty = v - fv;

            const int32_t maxI = static_cast<int32_t>(texW) - 1;
            const int32_t maxJ = static_cast<int32_t>(texH) - 1;
            auto clampIdx = [](int32_t k, int32_t hi) { return k < 0 ? 0 : (k > hi ? hi : k); };
            const int32_t i0 = clampIdx(static_cast<int32_t>(fu), maxI);
            const int32_t i1 = clampIdx(static_cast<int32_t>(fu) + 1, maxI);
            const int32_t j0 = clampIdx(static_cast<int32_t>(fv), maxJ);
            const int32_t j1 = clampIdx(static_cast<int32_t>(fv) + 1, maxJ);

            const float h00 = heights[static_cast<uint32_t>(j0) * texW + static_cast<uint32_t>(i0)];
            const float h10 = heights[static_cast<uint32_t>(j0) * texW + static_cast<uint32_t>(i1)];
            const float h01 = heights[static_cast<uint32_t>(j1) * texW + static_cast<uint32_t>(i0)];
            const float h11 = heights[static_cast<uint32_t>(j1) * texW + static_cast<uint32_t>(i1)];
            const float top = h00 + (h10 - h00) * tx;
            const float bottom = h01 + (h11 - h01) * tx;
            return top + (bottom - top) * ty;
        }

        // ---- Displacement CPU reference ---------------------------------------------------

        // Keep in step with heightfield.sh (heightfieldDisplace / heightfieldNormal).
        float DisplacedHeight(float heightScale, float height)
        {
            return -heightScale * height;
        }

        HeightfieldPoint DisplacedPosition(const float* heights, uint32_t texW, uint32_t texH, float texelsPerUnit,
                                           float heightScale, float x, float y)
        {
            HeightfieldPoint p;
            p.x = x;
            p.y = y;
            p.z = DisplacedHeight(heightScale, HeightAt(heights, texW, texH, texelsPerUnit, x, y));
            return p;
        }

        void DisplacedNormal(const float* heights, uint32_t texW, uint32_t texH, float texelsPerUnit,
                             float heightScale, float x, float y, float out[3])
        {
            out[0] = 0.0f; out[1] = 0.0f; out[2] = -1.0f;
            if (heights == nullptr || !(texelsPerUnit > 0.0f) || !std::isfinite(texelsPerUnit) || !std::isfinite(heightScale))
                return;
            const float d = 1.0f / texelsPerUnit;   // one texel
            const float hx = (HeightAt(heights, texW, texH, texelsPerUnit, x + d, y) - HeightAt(heights, texW, texH, texelsPerUnit, x - d, y)) / (2.0f * d);
            const float hy = (HeightAt(heights, texW, texH, texelsPerUnit, x, y + d) - HeightAt(heights, texW, texH, texelsPerUnit, x, y - d)) / (2.0f * d);
            const float nx = -heightScale * hx;
            const float ny = -heightScale * hy;
            const float len = std::sqrt(nx * nx + ny * ny + 1.0f);
            out[0] = nx / len;
            out[1] = ny / len;
            out[2] = -1.0f / len;
        }

        HeightfieldUniformBlock BuildHeightfieldUniforms(const HeightfieldChunkTable& table, const HeightfieldChunk& chunk,
                                                         const HeightfieldHeightSource& source, float heightScale,
                                                         const HeightfieldMaterial& material)
        {
            HeightfieldUniformBlock u = {};
            u.params[0] = heightScale;
            u.params[1] = source.texelsPerUnit;
            u.params[2] = static_cast<float>(source.texW);
            u.params[3] = static_cast<float>(source.texH);
            u.chunk[0] = static_cast<float>(chunk.gridX) * table.step;
            u.chunk[1] = static_cast<float>(chunk.gridY) * table.step;
            u.chunk[2] = table.extentX;
            u.chunk[3] = table.extentY;
            for (int c = 0; c < 4; ++c) u.base[c] = material.baseColour[c];

            float lx = material.lightDir[0], ly = material.lightDir[1], lz = material.lightDir[2];
            const float len = std::sqrt(lx * lx + ly * ly + lz * lz);
            if (!(len > 1e-6f) || !std::isfinite(len)) { lx = 0.0f; ly = 0.0f; lz = -1.0f; }
            else { lx /= len; ly /= len; lz /= len; }
            u.light[0] = lx; u.light[1] = ly; u.light[2] = lz;
            u.light[3] = material.ambient;
            u.shade[0] = material.diffuse;
            return u;
        }

        HeightfieldDrawCheck CheckHeightfieldDraw(const HeightfieldChunkTable& table, const uint32_t* chunkIds, uint32_t count)
        {
            if (count == 0) return HeightfieldDrawCheck::Empty;
            if (chunkIds == nullptr) return HeightfieldDrawCheck::NullIds;
            for (uint32_t k = 0; k < count; ++k)
            {
                if (chunkIds[k] >= table.chunkCount) return HeightfieldDrawCheck::InvalidChunk;
            }
            return HeightfieldDrawCheck::Ok;
        }

        uint16_t HeightfieldViewForPipeline(const RenderPipeline& pipeline)
        {
            const Dia::Core::StringCRC opaque("opaque");
            return pipeline.HasLayer(opaque) ? pipeline.ViewIdForLayer(opaque) : kHeightfieldViewSkip;
        }
    } // namespace Bgfx3D
} // namespace Dia
