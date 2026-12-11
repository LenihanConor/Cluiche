////////////////////////////////////////////////////////////////////////////////
// Filename: CellFieldRenderer.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx/Renderers/CellFieldRenderer.h"

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>

#include "DiaBgfx/Renderers/Ortho2D.h"
#include "DiaBgfx/Resources/BgfxTextureHandle.h"
#include "DiaBgfx/Resources/ShaderProgram.h"

#include <bgfx/bgfx.h>
#include <bx/math.h>

#include <memory>
#include <string.h>
#include <vector>

namespace Dia
{
    namespace Bgfx
    {
        // ---- Real bgfx texture factory ----------------------------------------

        bool BgfxCellFieldGpuTextureFactory::Create(uint16_t width, uint16_t height, CellFieldGpuTextureHandle& outHandle)
        {
            const uint64_t flags = BGFX_SAMPLER_POINT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
            std::unique_ptr<BgfxTextureHandle> tex(new BgfxTextureHandle(Dia::Core::StringCRC("CellFieldValueTexture")));
            if (!tex->CreateDynamic(width, height, TextureFormat::R32F, flags))
                return false;
            tex->SetUpdateCounter(mUpdateCounter);
            outHandle = tex->GetBgfxHandleIdx();
            mTextures[outHandle] = std::move(tex);
            return true;
        }

        void BgfxCellFieldGpuTextureFactory::SetUpdateCounter(uint32_t* counter)
        {
            mUpdateCounter = counter;
            for (auto& kv : mTextures)
                kv.second->SetUpdateCounter(counter);
        }

        void BgfxCellFieldGpuTextureFactory::Update(CellFieldGpuTextureHandle handle, const float* values, uint32_t count)
        {
            auto it = mTextures.find(handle);
            if (it == mTextures.end())
                return;
            const unsigned w = static_cast<unsigned>(it->second->GetSize().X());
            const unsigned h = static_cast<unsigned>(it->second->GetSize().Y());
            if (count != w * h)
                return;
            // Update copies the data (bgfx::copy), so the caller's (transient) buffer may be reused immediately.
            it->second->Update(0, 0, w, h, values, static_cast<size_t>(count) * sizeof(float));
        }

        void BgfxCellFieldGpuTextureFactory::Destroy(CellFieldGpuTextureHandle handle)
        {
            mTextures.erase(handle);   // ~BgfxTextureHandle destroys the bgfx texture
        }

        // ---- Real bgfx colour-map factory ---------------------------------------

        namespace
        {
            // Packed 0xRRGGBBAA -> memory bytes R,G,B,A (what an RGBA8 texture expects).
            void ToRgba8Bytes(const uint32_t* texels, uint32_t count, uint8_t* out)
            {
                for (uint32_t i = 0; i < count; ++i)
                {
                    out[i * 4 + 0] = static_cast<uint8_t>(texels[i] >> 24);
                    out[i * 4 + 1] = static_cast<uint8_t>(texels[i] >> 16);
                    out[i * 4 + 2] = static_cast<uint8_t>(texels[i] >> 8);
                    out[i * 4 + 3] = static_cast<uint8_t>(texels[i]);
                }
            }
        }

        bool BgfxCellFieldGpuColourMapFactory::CreateRgba8(uint32_t width, const uint32_t* texels, uint32_t count, bool linearFilter, CellFieldGpuColourMapHandle& outHandle)
        {
            if (count != width)
                return false;
            uint64_t flags = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
            if (!linearFilter)
                flags |= BGFX_SAMPLER_POINT;
            std::unique_ptr<BgfxTextureHandle> tex(new BgfxTextureHandle(Dia::Core::StringCRC("CellFieldColourMap")));
            if (!tex->CreateDynamic(width, 1, TextureFormat::RGBA8, flags))
                return false;
            std::vector<uint8_t> bytes(static_cast<size_t>(count) * 4u);
            ToRgba8Bytes(texels, count, bytes.data());
            tex->Update(0, 0, width, 1, bytes.data(), bytes.size());   // initial contents (not counted: counter attached below)
            tex->SetUpdateCounter(mUpdateCounter);
            outHandle = tex->GetBgfxHandleIdx();
            mTextures[outHandle] = std::move(tex);
            return true;
        }

        void BgfxCellFieldGpuColourMapFactory::SetUpdateCounter(uint32_t* counter)
        {
            mUpdateCounter = counter;
            for (auto& kv : mTextures)
                kv.second->SetUpdateCounter(counter);
        }

        void BgfxCellFieldGpuColourMapFactory::UpdateRgba8(CellFieldGpuColourMapHandle handle, const uint32_t* texels, uint32_t count)
        {
            auto it = mTextures.find(handle);
            if (it == mTextures.end() || static_cast<uint32_t>(it->second->GetSize().X()) != count)
                return;
            std::vector<uint8_t> bytes(static_cast<size_t>(count) * 4u);
            ToRgba8Bytes(texels, count, bytes.data());
            it->second->Update(0, 0, count, 1, bytes.data(), bytes.size());
        }

        void BgfxCellFieldGpuColourMapFactory::Destroy(CellFieldGpuColourMapHandle handle)
        {
            mTextures.erase(handle);   // ~BgfxTextureHandle destroys the bgfx texture
        }

        // ---- Command sink ------------------------------------------------------

        class CellFieldRenderer::Sink : public Dia::Graphics::ICellFieldCommandSink
        {
        public:
            explicit Sink(CellFieldRenderer& r) : mR(r) {}

            void OnCreate(Dia::Core::CellFieldLayerHandle handle, const Dia::Graphics::CellGridDesc& desc, Dia::Graphics::CellFieldValueKind kind) override
            {
                auto existing = mR.mLayers.find(handle.index);
                if (existing != mR.mLayers.end())
                {
                    mR.ReleaseLayer(existing->second);   // defensive: slot reused without Destroy
                    mR.mLayers.erase(existing);
                }

                const CellFieldGeometryCache::Entry* entry = mR.mGeometryCache.Acquire(desc);
                if (!entry)
                {
                    DIA_LOG_ERROR("CFL", "CellFieldRenderer: geometry acquire failed for layer %u", static_cast<unsigned>(handle.index));
                    return;
                }
                Layer layer;
                layer.generation = handle.generation;
                layer.width = desc.width;
                layer.height = desc.height;
                layer.cellSize = desc.cellSize;
                layer.kind = kind;
                layer.hasBounds = CellFieldGridBounds(desc.centresXY, desc.width, desc.height, desc.cellSize, layer.bounds);
                layer.geometryKey = CellFieldGeometryCache::MakeKey(desc);
                layer.geometry = entry->gpu;
                if (!mR.mTextureFactory.Create(desc.width, desc.height, layer.valueTexture))
                {
                    DIA_LOG_ERROR("CFL", "CellFieldRenderer: value texture create failed for layer %u", static_cast<unsigned>(handle.index));
                    mR.mGeometryCache.Release(layer.geometryKey);
                    return;
                }
                mR.mLayers[handle.index] = layer;
                ++mR.mLayersCreated;
            }

            void OnUpdate(Dia::Core::CellFieldLayerHandle handle, const float* values, uint32_t count) override
            {
                auto it = mR.mLayers.find(handle.index);
                if (it == mR.mLayers.end())
                {
                    ++mR.mStats.unbuiltLayerRequests;   // layer build failed (dropped): skipped and counted
                    return;
                }
                if (it->second.generation != handle.generation)
                    return;   // stale: skipped
                if (count != static_cast<uint32_t>(it->second.width) * it->second.height)
                    return;
                mR.mTextureFactory.Update(it->second.valueTexture, values, count);
                if (it->second.kind == Dia::Graphics::CellFieldValueKind::Category)
                {
                    it->second.values.assign(values, values + count);
                    ++it->second.valueVersion;
                }
            }

            void OnDestroy(Dia::Core::CellFieldLayerHandle handle) override
            {
                auto it = mR.mLayers.find(handle.index);
                if (it == mR.mLayers.end() || it->second.generation != handle.generation)
                    return;
                mR.ReleaseLayer(it->second);
                mR.mLayers.erase(it);
            }

        private:
            CellFieldRenderer& mR;
        };

        // ---- Renderer ----------------------------------------------------------

        CellFieldRenderer::CellFieldRenderer(unsigned short viewId, ShaderProgram* program, Dia::Graphics::CellFieldRegistry* registry)
            : mViewId(viewId), mProgram(program), mRegistry(registry)
            , mTextureFactory(mOwnedTextureFactory), mColourMapFactory(mOwnedColourMapFactory)
            , mGeometryCache(mOwnedGeometryFactory)
        {
            mGeometryCache.AddBuilder(&mHexBuilder);
        }

        CellFieldRenderer::CellFieldRenderer(unsigned short viewId, ShaderProgram* program, Dia::Graphics::CellFieldRegistry* registry,
                                             ICellFieldGpuGeometryFactory& geometryFactory, ICellFieldGpuTextureFactory& textureFactory,
                                             ICellFieldGpuColourMapFactory& colourMapFactory)
            : mViewId(viewId), mProgram(program), mRegistry(registry)
            , mTextureFactory(textureFactory), mColourMapFactory(colourMapFactory)
            , mGeometryCache(geometryFactory)
        {
            mGeometryCache.AddBuilder(&mHexBuilder);
        }

        CellFieldRenderer::~CellFieldRenderer()
        {
            Shutdown();
        }

        void CellFieldRenderer::SetCamera(const Dia::Graphics::Camera2D& camera) { mCamera = camera; }
        void CellFieldRenderer::OnCanvasSizeChanged(const Dia::Maths::Vector2D& size) { mCanvasSize = size; }

        void CellFieldRenderer::SetDynTexUpdateCounter(uint32_t* counter)
        {
            mOwnedTextureFactory.SetUpdateCounter(counter);
            mOwnedColourMapFactory.SetUpdateCounter(counter);
        }

        void CellFieldRenderer::ReleaseLayer(Layer& layer)
        {
            mTextureFactory.Destroy(layer.valueTexture);
            mGeometryCache.Release(layer.geometryKey);
            ++mLayersReleased;
        }

        void CellFieldRenderer::DrainRegistry()
        {
            DIA_PROFILE_SCOPE("CellField.DrainRegistry", Dia::Observation::Profile::Category::kDiaGraphics);
            DIA_TRACE_ZONE("cellfield.drain", Dia::Observation::Trace::Category::kDiaGraphics);
            if (!mRegistry)
                return;
            Sink sink(*this);
            mRegistry->Drain(sink);
        }

        void CellFieldRenderer::Draw(const Dia::Graphics::CellFieldFrameData& frame)
        {
            DrainRegistry();
            DIA_PROFILE_SCOPE("CellField.Draw", Dia::Observation::Profile::Category::kDiaGraphics);
            DIA_TRACE_ZONE("cellfield.draw", Dia::Observation::Trace::Category::kDiaGraphics);
            if (!mRegistry)
                return;

            mLastPlan.clear();
            bool viewReady = false;
            const auto& requests = frame.GetCellFieldFrameData();
            for (unsigned int i = 0; i < requests.Size(); ++i)
            {
                const Dia::Core::CellFieldDrawRequest& request = requests[i];
                DIA_TRACE_ZONE("cellfield.draw_layer", Dia::Observation::Trace::Category::kDiaGraphics);
                if (!mRegistry->ResolveHandle(request.layer))
                    continue;   // stale: counted by the registry
                auto it = mLayers.find(request.layer.index);
                if (it == mLayers.end())
                {
                    ++mStats.unbuiltLayerRequests;   // live in the registry but its build failed: dropped
                    continue;
                }
                if (it->second.generation != request.layer.generation)
                    continue;
                Layer& layer = it->second;

                // The colour map is looked up in the table matching the layer kind: Category ->
                // palette, Float -> ramp. A mismatched id (ramp id on a Category layer, palette id
                // on a Float layer) is therefore an unknown colour map: skipped and counted.
                const bool isCategory = layer.kind == Dia::Graphics::CellFieldValueKind::Category;
                Dia::Graphics::CellFieldPaletteData palette;
                Dia::Graphics::CellFieldRampData ramp;
                const bool found = isCategory ? mRegistry->GetPalette(request.colourMap, palette)
                                              : mRegistry->GetRamp(request.colourMap, ramp);
                if (!found)
                {
                    ++mStats.unknownColourMaps;
                    if (mWarnedUnknownColourMaps.insert(request.colourMap).second)
                        DIA_LOG_WARNING("CFL", "CellFieldRenderer: unknown %s id 0x%08X, draw skipped",
                                        isCategory ? "palette" : "ramp", static_cast<unsigned>(request.colourMap));
                    continue;
                }

                CellFieldLayerInfo info;
                info.width = layer.width;
                info.height = layer.height;
                info.cellSize = layer.cellSize;
                info.kind = layer.kind;

                // Elevation layer: resolved only when requested with strength > 0. Stale handles are
                // counted by ResolveHandle; stale / unknown / non-float / mismatched grids simply
                // disable hillshade for this draw (BuildCellFieldDrawParams checks kind and size).
                CellFieldLayerInfo elevInfo;
                const Layer* elevLayer = nullptr;
                if (request.elevationLayer.IsValid() && request.hillshadeStrength > 0.0f &&
                    mRegistry->ResolveHandle(request.elevationLayer))
                {
                    auto eit = mLayers.find(request.elevationLayer.index);
                    if (eit != mLayers.end() && eit->second.generation == request.elevationLayer.generation)
                    {
                        elevLayer = &eit->second;
                        elevInfo.width = elevLayer->width;
                        elevInfo.height = elevLayer->height;
                        elevInfo.cellSize = elevLayer->cellSize;
                        elevInfo.kind = elevLayer->kind;
                    }
                }

                CellFieldDrawParams params;
                if (!BuildCellFieldDrawParams(request, info, isCategory ? &palette : nullptr, isCategory ? nullptr : &ramp, params,
                                              elevLayer ? &elevInfo : nullptr))
                    continue;
                const bool hillshade = params.params1[3] > 0.5f;
                CellFieldGpuTextureHandle elevationTexture = hillshade ? elevLayer->valueTexture : 0;
                if (!hillshade)
                {
                    if (!EnsureDummyElevation())
                        continue;
                    elevationTexture = mDummyElevation;
                }

                CellFieldGpuColourMapHandle colourMap = 0;
                if (isCategory)
                {
                    if (!EnsurePaletteTexture(request.colourMap, palette, colourMap))
                        continue;
                    CountOutOfRange(layer, request.colourMap, palette);
                }
                else if (!EnsureRampTexture(request.colourMap, ramp, colourMap))
                    continue;

                // Plan the submits (backdrop first, then the layer). Counted before the GPU path so
                // a null program (tests) records exactly what a real draw would submit.
                const bool backdrop = layer.hasBounds && CellFieldNeedsBackdrop(request.inset, request.backdropColour);
                CellFieldPlannedSubmit planned;
                if (backdrop)
                {
                    planned.backdrop = true;
                    mLastPlan.push_back(planned);
                    ++mStats.drawCalls;
                    ++mStats.backdropDraws;
                }
                planned.backdrop = false;
                planned.hillshade = hillshade;
                mLastPlan.push_back(planned);
                ++mStats.drawCalls;

                if (!mProgram)
                    continue;   // no GPU path (tests): everything above still ran
                if (!viewReady)
                {
                    SetupView();
                    viewReady = true;
                }
                if (backdrop)
                    SubmitBackdrop(layer, params);
                SubmitLayer(layer, params, colourMap, elevationTexture);
            }
        }

        // Palette textures are keyed by colour-map id and carry the registry revision they were
        // baked from. A draw never uploads unless the id is new or the palette was re-registered,
        // so switching colourMap between draws costs nothing after each palette's first use.
        bool CellFieldRenderer::EnsurePaletteTexture(uint32_t id, const Dia::Graphics::CellFieldPaletteData& palette, CellFieldGpuColourMapHandle& outHandle)
        {
            uint32_t texels[Dia::Graphics::CellFieldRegistry::kMaxPaletteColours];
            auto it = mPaletteTextures.find(id);
            if (it != mPaletteTextures.end())
            {
                if (it->second.revision != palette.revision)
                {
                    DIA_PROFILE_SCOPE("CellField.PaletteBake", Dia::Observation::Profile::Category::kDiaGraphics);
                    DIA_TRACE_ZONE("cellfield.colourmap_upload", Dia::Observation::Trace::Category::kDiaGraphics);
                    Dia::Graphics::BakePalette(palette.colours, palette.count, palette.fallback, texels);
                    mColourMapFactory.UpdateRgba8(it->second.handle, texels, Dia::Graphics::CellFieldRegistry::kMaxPaletteColours);
                    it->second.revision = palette.revision;
                    ++mStats.colourMapUploads;
                }
                outHandle = it->second.handle;
                return true;
            }

            DIA_PROFILE_SCOPE("CellField.PaletteBake", Dia::Observation::Profile::Category::kDiaGraphics);
            DIA_TRACE_ZONE("cellfield.colourmap_upload", Dia::Observation::Trace::Category::kDiaGraphics);
            Dia::Graphics::BakePalette(palette.colours, palette.count, palette.fallback, texels);
            ColourMapTexture entry;
            if (!mColourMapFactory.CreateRgba8(Dia::Graphics::CellFieldRegistry::kMaxPaletteColours, texels,
                                               Dia::Graphics::CellFieldRegistry::kMaxPaletteColours, false, entry.handle))
            {
                DIA_LOG_ERROR("CFL", "CellFieldRenderer: palette texture create failed for id 0x%08X", static_cast<unsigned>(id));
                return false;
            }
            entry.revision = palette.revision;
            mPaletteTextures[id] = entry;
            ++mStats.colourMapUploads;
            mStats.colourMapsResident = static_cast<uint32_t>(mPaletteTextures.size() + mRampTextures.size());
            outHandle = entry.handle;
            return true;
        }

        // Ramp textures: 256 x 1, linear filtered, keyed by id + registry revision. Range
        // (rampMin/rampMax) is a uniform, so changing it or switching ramps uploads no value data.
        bool CellFieldRenderer::EnsureRampTexture(uint32_t id, const Dia::Graphics::CellFieldRampData& ramp, CellFieldGpuColourMapHandle& outHandle)
        {
            const uint32_t kTexels = Dia::Graphics::CellFieldRegistry::kRampTexels;
            uint32_t texels[Dia::Graphics::CellFieldRegistry::kRampTexels];
            auto it = mRampTextures.find(id);
            if (it != mRampTextures.end())
            {
                if (it->second.revision != ramp.revision)
                {
                    DIA_PROFILE_SCOPE("CellField.RampBake", Dia::Observation::Profile::Category::kDiaGraphics);
                    DIA_TRACE_ZONE("cellfield.colourmap_upload", Dia::Observation::Trace::Category::kDiaGraphics);
                    Dia::Graphics::BakeRamp(ramp.stops, ramp.count, texels);
                    mColourMapFactory.UpdateRgba8(it->second.handle, texels, kTexels);
                    it->second.revision = ramp.revision;
                    ++mStats.colourMapUploads;
                }
                outHandle = it->second.handle;
                return true;
            }

            DIA_PROFILE_SCOPE("CellField.RampBake", Dia::Observation::Profile::Category::kDiaGraphics);
            DIA_TRACE_ZONE("cellfield.colourmap_upload", Dia::Observation::Trace::Category::kDiaGraphics);
            Dia::Graphics::BakeRamp(ramp.stops, ramp.count, texels);
            ColourMapTexture entry;
            if (!mColourMapFactory.CreateRgba8(kTexels, texels, kTexels, true, entry.handle))
            {
                DIA_LOG_ERROR("CFL", "CellFieldRenderer: ramp texture create failed for id 0x%08X", static_cast<unsigned>(id));
                return false;
            }
            entry.revision = ramp.revision;
            mRampTextures[id] = entry;
            ++mStats.colourMapUploads;
            mStats.colourMapsResident = static_cast<uint32_t>(mPaletteTextures.size() + mRampTextures.size());
            outHandle = entry.handle;
            return true;
        }

        // "A category id outside the palette draws the fallback colour and increments a counter."
        // Mechanism: the layer keeps a CPU copy of its last Update; the cells outside the bound
        // palette are counted by a scan that reruns only when (valueVersion, palette id, palette
        // revision) changes. A static layer costs one scan, not one per frame; the counter is
        // cumulative over scans (i.e. over distinct (values, palette) combinations drawn).
        void CellFieldRenderer::CountOutOfRange(Layer& layer, uint32_t paletteId, const Dia::Graphics::CellFieldPaletteData& palette)
        {
            if (layer.values.empty())
                return;
            if (layer.scanned && layer.scanValueVersion == layer.valueVersion &&
                layer.scanPaletteId == paletteId && layer.scanPaletteRevision == palette.revision)
                return;

            DIA_PROFILE_SCOPE("CellField.CountOutOfRange", Dia::Observation::Profile::Category::kDiaGraphics);
            uint64_t outOfRange = 0;
            uint32_t index = 0;
            for (float v : layer.values)
            {
                if (!CellFieldPaletteIndex(palette, v, index))
                    ++outOfRange;
            }
            layer.scanned = true;
            layer.scanValueVersion = layer.valueVersion;
            layer.scanPaletteId = paletteId;
            layer.scanPaletteRevision = palette.revision;
            mStats.outOfRangeCategoryCells += outOfRange;
            if (outOfRange > 0 && mWarnedOutOfRangePalettes.insert(paletteId).second)
                DIA_LOG_WARNING("CFL", "CellFieldRenderer: %llu cell(s) outside palette 0x%08X (fallback colour drawn); further scans counted, not logged",
                                static_cast<unsigned long long>(outOfRange), static_cast<unsigned>(paletteId));
        }

        CellFieldRendererStats CellFieldRenderer::GetRendererStats() const
        {
            CellFieldRendererStats s = mStats;
            s.valueTexturesResident = static_cast<uint32_t>(mLayers.size()) + (mHasDummyElevation ? 1u : 0u);
            const CellFieldGeometryStats g = mGeometryCache.Stats();
            s.geometryBytes = g.gpuBytes;
            s.geometryEntries = g.liveEntries;
            return s;
        }

        void CellFieldRenderer::GetViewMatrix(float outMatrix[16], bool homogeneousDepth) const
        {
            BuildOrtho2D(mCamera, mCanvasSize, outMatrix, homogeneousDepth);
        }

        void CellFieldRenderer::SetupView()
        {
            const float cw = mCanvasSize.X();
            const float ch = mCanvasSize.Y();
            if (cw < 1.0f || ch < 1.0f)
                return;

            float ortho[16];
            GetViewMatrix(ortho, bgfx::getCaps()->homogeneousDepth);
            bgfx::setViewMode(mViewId, bgfx::ViewMode::Sequential);   // keep backdrop-then-layer submit order
            bgfx::setViewTransform(mViewId, nullptr, ortho);
            bgfx::setViewRect(mViewId, 0, 0, static_cast<uint16_t>(cw), static_cast<uint16_t>(ch));
        }

        namespace
        {
            struct CellFieldUniforms
            {
                bgfx::UniformHandle params0, params1, params2, gridInfo, fallback, backdrop, lightDir;
                bgfx::UniformHandle sColour, sValue, sElevation;
            };

            const CellFieldUniforms& GetCellFieldUniforms()
            {
                static CellFieldUniforms u;
                static bool created = false;
                if (!created)
                {
                    u.params0   = bgfx::createUniform("u_params0", bgfx::UniformType::Vec4);
                    u.params1   = bgfx::createUniform("u_params1", bgfx::UniformType::Vec4);
                    u.params2   = bgfx::createUniform("u_params2", bgfx::UniformType::Vec4);
                    u.gridInfo  = bgfx::createUniform("u_gridInfo", bgfx::UniformType::Vec4);
                    u.fallback  = bgfx::createUniform("u_fallbackColour", bgfx::UniformType::Vec4);
                    u.backdrop  = bgfx::createUniform("u_backdropColour", bgfx::UniformType::Vec4);
                    u.lightDir  = bgfx::createUniform("u_lightDir", bgfx::UniformType::Vec4);
                    u.sColour   = bgfx::createUniform("u_paletteOrRamp", bgfx::UniformType::Sampler);
                    u.sValue    = bgfx::createUniform("u_valueTexture", bgfx::UniformType::Sampler);
                    u.sElevation = bgfx::createUniform("u_elevationTexture", bgfx::UniformType::Sampler);
                    created = true;
                }
                return u;
            }
        }

        // Backdrop: one quad (6-vertex triangle list, transient buffer, no index buffer) covering
        // the layer's grid bounds, drawn in mapMode 2 (flat u_backdropColour) before the layer.
        // Vertices use the VertexCellField layout with offset (0,0), so the vertex shader's
        // centre + offset*cellSize*(1-inset) resolves to centre = the quad corner, whatever the inset.
        void CellFieldRenderer::SubmitBackdrop(const Layer& layer, const CellFieldDrawParams& params)
        {
            if (!mProgram || !mProgram->IsValid() || !layer.hasBounds)
                return;
            DIA_PROFILE_SCOPE("CellField.SubmitBackdrop", Dia::Observation::Profile::Category::kDiaGraphics);

            bgfx::VertexLayout vlayout;
            vlayout.begin()
                .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
                .add(bgfx::Attrib::TexCoord1, 2, bgfx::AttribType::Float)
                .add(bgfx::Attrib::TexCoord2, 4, bgfx::AttribType::Float)
                .add(bgfx::Attrib::Color0,    4, bgfx::AttribType::Uint8, true)
                .end();
            if (bgfx::getAvailTransientVertexBuffer(6, vlayout) < 6)
                return;
            bgfx::TransientVertexBuffer tvb;
            bgfx::allocTransientVertexBuffer(&tvb, 6, vlayout);

            const CellFieldBounds& b = layer.bounds;
            const float xs[6] = { b.minX, b.maxX, b.maxX, b.minX, b.maxX, b.minX };
            const float ys[6] = { b.minY, b.minY, b.maxY, b.minY, b.maxY, b.maxY };
            Dia::Graphics::VertexCellField* v = reinterpret_cast<Dia::Graphics::VertexCellField*>(tvb.data);
            for (int i = 0; i < 6; ++i)
            {
                memset(&v[i], 0, sizeof(v[i]));
                v[i].centre[0] = xs[i];
                v[i].centre[1] = ys[i];
                for (int k = 0; k < 4; ++k)
                    v[i].cellIndices[k] = -1.0f;
            }

            const CellFieldUniforms& u = GetCellFieldUniforms();
            CellFieldDrawParams backdropParams = params;
            backdropParams.params1[2] = static_cast<float>(static_cast<uint32_t>(CellFieldMapMode::Backdrop));
            bgfx::setUniform(u.params0, backdropParams.params0);
            bgfx::setUniform(u.params1, backdropParams.params1);
            bgfx::setUniform(u.params2, backdropParams.params2);
            bgfx::setUniform(u.gridInfo, backdropParams.gridInfo);
            bgfx::setUniform(u.fallback, backdropParams.fallbackColour);
            bgfx::setUniform(u.backdrop, backdropParams.backdropColour);
            bgfx::setUniform(u.lightDir, backdropParams.lightDir);

            bgfx::setVertexBuffer(0, &tvb);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_BLEND_ALPHA);   // depth off
            bgfx::submit(mViewId, bgfx::ProgramHandle{ mProgram->GetProgramHandle() });
        }

        bool CellFieldRenderer::EnsureDummyElevation()
        {
            if (mHasDummyElevation)
                return true;
            if (!mTextureFactory.Create(1, 1, mDummyElevation))
            {
                DIA_LOG_ERROR("CFL", "CellFieldRenderer: dummy elevation texture create failed");
                return false;
            }
            mHasDummyElevation = true;
            return true;
        }

        void CellFieldRenderer::SubmitLayer(const Layer& layer, const CellFieldDrawParams& params,
                                            CellFieldGpuColourMapHandle colourMap, CellFieldGpuTextureHandle elevationTexture)
        {
            if (!mProgram || !mProgram->IsValid())
                return;
            DIA_PROFILE_SCOPE("CellField.SubmitLayer", Dia::Observation::Profile::Category::kDiaGraphics);

            const CellFieldUniforms& u = GetCellFieldUniforms();

            bgfx::setUniform(u.params0, params.params0);
            bgfx::setUniform(u.params1, params.params1);
            bgfx::setUniform(u.params2, params.params2);
            bgfx::setUniform(u.gridInfo, params.gridInfo);
            bgfx::setUniform(u.fallback, params.fallbackColour);
            bgfx::setUniform(u.backdrop, params.backdropColour);
            bgfx::setUniform(u.lightDir, params.lightDir);

            const bgfx::TextureHandle value = { static_cast<uint16_t>(layer.valueTexture) };
            bgfx::setTexture(0, u.sColour, bgfx::TextureHandle{ static_cast<uint16_t>(colourMap) });
            bgfx::setTexture(1, u.sValue, value);
            // The shader samples stage 2 unconditionally (result unused when hasElevation == 0):
            // the elevation layer's texture when hillshade is active, else the 1x1 dummy.
            bgfx::setTexture(2, u.sElevation, bgfx::TextureHandle{ static_cast<uint16_t>(elevationTexture) });

            bgfx::setVertexBuffer(0, bgfx::VertexBufferHandle{ BgfxCellFieldGpuGeometryFactory::VertexBuffer(layer.geometry) });
            bgfx::setIndexBuffer(bgfx::IndexBufferHandle{ BgfxCellFieldGpuGeometryFactory::IndexBuffer(layer.geometry) });
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_BLEND_ALPHA);
            bgfx::submit(mViewId, bgfx::ProgramHandle{ mProgram->GetProgramHandle() });
        }

        void CellFieldRenderer::Shutdown()
        {
            if (!mShutdownLogged)
            {
                mShutdownLogged = true;
                const CellFieldRendererStats s = GetRendererStats();
                DIA_LOG_INFO("CFL", "CellFieldRenderer shutdown: layers created %llu / released %llu (%zu still alive), draw calls %llu (%llu backdrop), "
                             "colour-map uploads %llu, unknown colour maps %llu, out-of-range cells %llu, unbuilt requests %llu, geometry builds %u",
                             static_cast<unsigned long long>(mLayersCreated), static_cast<unsigned long long>(mLayersReleased), mLayers.size(),
                             static_cast<unsigned long long>(s.drawCalls), static_cast<unsigned long long>(s.backdropDraws),
                             static_cast<unsigned long long>(s.colourMapUploads), static_cast<unsigned long long>(s.unknownColourMaps),
                             static_cast<unsigned long long>(s.outOfRangeCategoryCells), static_cast<unsigned long long>(s.unbuiltLayerRequests),
                             static_cast<unsigned>(mGeometryCache.Stats().geometryBuilds));
            }
            for (auto& kv : mLayers)
                mTextureFactory.Destroy(kv.second.valueTexture);
            mLayers.clear();
            if (mHasDummyElevation)
            {
                mTextureFactory.Destroy(mDummyElevation);
                mHasDummyElevation = false;
            }
            for (auto& kv : mPaletteTextures)
                mColourMapFactory.Destroy(kv.second.handle);
            mPaletteTextures.clear();
            for (auto& kv : mRampTextures)
                mColourMapFactory.Destroy(kv.second.handle);
            mRampTextures.clear();
            mStats.colourMapsResident = 0;
            mGeometryCache.Shutdown();
        }

    } // namespace Bgfx
} // namespace Dia
