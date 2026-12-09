////////////////////////////////////////////////////////////////////////////////
// Filename: MeshRenderer.h
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaCore/CRC/StringCRC.h>
#include <cstdint>

namespace Dia { namespace Graphics3D { class Mesh3DFrameData; struct Mesh3DDrawCommand; } }
namespace Dia { namespace Mesh3D { class Mesh3DAssetHandler; } }

#include <DiaBgfx3D/MeshPassLighting.h>

namespace Dia
{
    namespace Bgfx3D
    {
        class MeshGpuCache;
        class MaterialRegistry;
        struct MaterialDescriptor;

        class MeshRenderer
        {
        public:
            MeshRenderer(unsigned short viewId, MeshGpuCache* cache,
                         MaterialRegistry* materials,
                         Dia::Mesh3D::Mesh3DAssetHandler* meshHandler);
            ~MeshRenderer();

            // Must be called once after bgfx::init() before any Draw(). Separated
            // from the ctor so construction is bgfx-free (unit-test friendly).
            void InitUniforms();

            void Draw(const Dia::Graphics3D::Mesh3DFrameData& frameData,
                      const MeshPassLighting& lighting);

            // ---- Shared per-draw state (also used by InstancedMeshRenderer, so instanced and
            // non-instanced meshes go through one code path; Feature G AC 5). Render thread, after
            // InitUniforms. Each sets bgfx draw state for the next submit.

            // Directional lights, ambient, light view-proj, camera position and (when valid) the shadow map.
            void BindLighting(const MeshPassLighting& lighting);

            // Material uniforms and textures (base colour, albedo, normal map, ORM + PBR params).
            // False when the material has no valid program (nothing bound); true otherwise with the
            // material's program idx (bgfx::ProgramHandle::idx) in outProgramIdx.
            bool BindMaterial(const MaterialDescriptor& mat, unsigned short& outProgramIdx);

            // Render state of an opaque mesh draw (colour + depth write, depth test less, no culling).
            static uint64_t MeshRenderState();

        private:
            void DrawCommand(const Dia::Graphics3D::Mesh3DDrawCommand& cmd,
                             const MeshPassLighting& lighting);

            unsigned short                   mViewId;
            MeshGpuCache*                    mCache;
            MaterialRegistry*                mMaterials;
            Dia::Mesh3D::Mesh3DAssetHandler* mMeshHandler;

            // bgfx uniform handles — created once in ctor, destroyed in dtor.
            unsigned short  mUDirLightDir;     // bgfx::UniformHandle::idx
            unsigned short  mUDirLightColour;
            unsigned short  mUAmbient;
            unsigned short  mUBaseColour;
            unsigned short  mULightViewProj;
            unsigned short  mSShadowMap;       // bgfx::UniformHandle::idx (sampler)
            unsigned short  mSAlbedo;          // bgfx::UniformHandle::idx (sampler)
            unsigned short  mSNormalMap;       // bgfx::UniformHandle::idx (sampler)
            unsigned short  mFlatNormalTexture; // bgfx::TextureHandle::idx (1×1 flat-normal default)
            unsigned short  mWhiteTexture;      // bgfx::TextureHandle::idx (1×1 white albedo default)
            unsigned short  mUCameraPos;        // bgfx::UniformHandle::idx — u_cameraPos vec4
            unsigned short  mUPbrParams;        // bgfx::UniformHandle::idx — u_pbrParams vec4
            unsigned short  mSOrm;              // bgfx::UniformHandle::idx (sampler) — s_orm
            unsigned short  mDefaultOrmTexture; // bgfx::TextureHandle::idx — 1×1 ORM default

            static constexpr unsigned int kMaxWarnedIds = 16;
            Dia::Core::StringCRC mWarnedMissing[kMaxWarnedIds];
            unsigned int         mWarnedMissingCount = 0;
        };

    } // namespace Bgfx3D
} // namespace Dia
