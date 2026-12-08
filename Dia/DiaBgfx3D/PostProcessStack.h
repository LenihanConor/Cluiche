////////////////////////////////////////////////////////////////////////////////
// Filename: PostProcessStack.h
//
// Feature D (Post-Process Stack): one full-screen composite over the scene target's colour
// and depth, drawn to the framebuffer bound to the composite view within a viewport rect
// (split-screen safe).
//
// Tasks 1 and 8 scope: the parameter structs (all effects off), the composite built from the effect
// includes (Shaders/3d/post/*.sh) and the uniform upload. The effect bodies are tasks 2-5; until then
// CompositeParams is uploaded but does not change the output (every effect off == identity).
//
// View order: the composite draws on kPostCompositeViewId, which IS the scene-present view
// (see SceneTargetPresent.h): after the scene views 0-3 and before the entity / debug2D /
// UI / ImGui views 4-7, so those draw unmodified over it. A canvas that runs the stack
// should set SetPresentSceneTarget(false) so the plain present blit does not also draw there.
//
// Sampler stages bound (same convention as PostPassRunner): 0 s_sceneColour, 1 s_sceneDepth
// (when the scene target has sampleable depth), 2 s_prev (the scene colour: the composite is
// the first pass). Uniform u_postParams (vec4) x = exposure (1: unchanged).
//
// No bgfx types in this header (RB-006); no STL (PD-004).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaBgfx3D/ParticleParamLimits.h>
#include <DiaBgfx3D/SceneTargetPresent.h>
#include <cstddef>
#include <cstdint>

namespace Dia { namespace Bgfx { class ShaderProgram; class RenderTarget; } }
namespace Dia { namespace Graphics3D { struct Camera3D; } }

namespace Dia
{
    namespace Bgfx3D
    {
        // The composite shares the scene-present view: ordered after views 0-3, before 4-7.
        constexpr uint16_t kPostCompositeViewId = kScenePresentViewId;

        constexpr size_t kPostProcessMaxPasses = 8;

        struct TiltShiftParams { float strength = 0; float focusY = 0.42f; float bandHalfWidth = 0.12f; float maxBlurPx = 7; };
        struct HazeParams      { float strength = 0; float startDistance = 0; float scaleDistance = 1; uint32_t colour = 0; float maxBlend = 0.85f; };
        struct SkyParams       { bool enabled = false; uint32_t horizon = 0, zenith = 0, cloud = 0; float cloudAmount = 0.5f;
                                 float cloudScale = 3.0f, cloudDriftSpeed = 0.02f, cloudEdgeInk = 0.5f; float depthThreshold = 0.99999f; };
        struct SilhouetteParams{ bool enabled = false; uint32_t inkColour = 0xFF20242A; float threshold = 0.025f; float softness = 0.035f;
                                 float wobblePx = 0.8f; float wobbleHz = 12.0f; };
        struct CompositeParams { TiltShiftParams tilt; HazeParams haze; SkyParams sky; SilhouetteParams silhouette; float vignette = 0; };

        // Ranges and defaults of every CompositeParams float field, mirroring the shipped sidecar
        // Data/composite_params.schema.json (keys are the dotted member paths, e.g. "haze.maxBlend";
        // a unit test cross-checks them). Colours ship as RGBA8 channels in the sidecar and bools as
        // 0/1 ints; neither can be out of range, so only the floats are tabulated and clamped.
        constexpr ParticleFieldRange kCompositeRanges[] =
        {
            { "tilt.strength",        0.0f, 1.0f, 0.0f },
            { "tilt.focusY",          0.0f, 1.0f, 0.42f },
            { "tilt.bandHalfWidth",   0.0f, 1.0f, 0.12f },
            { "tilt.maxBlurPx",       0.0f, 32.0f, 7.0f },
            { "haze.strength",        0.0f, 1.0f, 0.0f },
            { "haze.startDistance",   0.0f, 10000.0f, 0.0f },
            { "haze.scaleDistance",   0.001f, 100000.0f, 1.0f },
            { "haze.maxBlend",        0.0f, 1.0f, 0.85f },
            { "sky.cloudAmount",      0.0f, 1.0f, 0.5f },
            { "sky.cloudScale",       0.01f, 100.0f, 3.0f },
            { "sky.cloudDriftSpeed",  -10.0f, 10.0f, 0.02f },
            { "sky.cloudEdgeInk",     0.0f, 1.0f, 0.5f },
            { "sky.depthThreshold",   0.5f, 1.0f, 0.99999f },
            { "silhouette.threshold", 0.0f, 1.0f, 0.025f },
            { "silhouette.softness",  0.0f, 1.0f, 0.035f },
            { "silhouette.wobblePx",  0.0f, 16.0f, 0.8f },
            { "silhouette.wobbleHz",  0.0f, 120.0f, 12.0f },
            { "vignette",             0.0f, 1.0f, 0.0f },
        };
        constexpr uint32_t kCompositeRangeCount = sizeof(kCompositeRanges) / sizeof(kCompositeRanges[0]);

        // Clamps every float field to its sidecar range (NaN becomes the default). Logs ONE warning
        // (channel BGFX) per call when anything changed. Returns how many fields were out of range.
        uint32_t ClampCompositeParams(CompositeParams& params);

        // Depth convention the composite shader mirrors. bgfx on D3D11 has depth [0,1]
        // (homogeneousDepth false); GL-style [-1,1] only when the caps say so.
        struct DepthConvention
        {
            float nearZ = 0.1f;
            float farZ = 1000.0f;
            bool  ortho = false;
            bool  homogeneousDepth = false;
        };

        // View-space distance z of a depth-buffer value d in [0,1].
        //  D3D range : persp z = n*f / (f - d*(f - n));        ortho z = n + d*(f - n)
        //  GL range  : persp z = 2nf / (f + n - (2d-1)*(f-n)); ortho z = n + (d*0.5 + 0.5)*(f - n)
        //  (the two perspective forms are algebraically equal for the stored d; the code uses one stable form)
        float LinearizeDepth(float d, float nearZ, float farZ, bool isOrtho, bool homogeneousDepth);
        inline float LinearizeDepth(float d, const DepthConvention& c)
        {
            return LinearizeDepth(d, c.nearZ, c.farZ, c.ortho, c.homogeneousDepth);
        }

        // Camera3D has no ortho flag: SetOrthographic sets fovYDeg to 0, SetPerspective sets it > 0.
        bool CameraIsOrthographic(const Dia::Graphics3D::Camera3D& camera);
        DepthConvention MakeDepthConvention(const Dia::Graphics3D::Camera3D& camera, bool homogeneousDepth);
        // bgfx::getCaps()->homogeneousDepth (needs a live bgfx context; false without one).
        bool QueryHomogeneousDepth();
        // Uniform u_depthParams layout: x near, y far, z ortho (0/1), w homogeneousDepth (0/1).
        void PackDepthUniform(const DepthConvention& convention, float out[4]);

        // The CompositeParams uniform block: kCompositeUniformCount vec4s, uploaded every Draw. Names and
        // layout mirror Shaders/3d/post/params.sh (a unit test pins the packing). Colours unpack from the
        // RGBA8 word (R = bits 0-7) to 0..1. `timeSeconds` and the target size feed u_postMisc.
        constexpr uint32_t kCompositeUniformCount = 12;
        extern const char* const kCompositeUniformNames[kCompositeUniformCount];
        void PackCompositeUniforms(const CompositeParams& params, float timeSeconds, uint16_t width, uint16_t height,
                                   float out[kCompositeUniformCount][4]);

        // Pixel rectangle inside the target, origin top-left (y down), like a split-screen pane.
        struct ViewportRect
        {
            uint16_t x = 0, y = 0, w = 0, h = 0;
        };

        // What an IPostPass reads. Texture indices are renderer-internal handle indices
        // (UINT16_MAX = none); `camera` is the camera the scene was drawn with.
        struct PostInputs
        {
            uint16_t colourTextureIdx = UINT16_MAX;
            uint16_t depthTextureIdx = UINT16_MAX;
            const Dia::Graphics3D::Camera3D* camera = nullptr;
            ViewportRect rect;
        };

        class IPostPass
        {
        public:
            virtual ~IPostPass() {}
            virtual void Draw(const PostInputs& inputs) = 0;
        };

        class PostProcessStack
        {
        public:
            PostProcessStack() = default;
            ~PostProcessStack() = default;
            PostProcessStack(const PostProcessStack&) = delete;
            PostProcessStack& operator=(const PostProcessStack&) = delete;

            // `compositeProgram` is the cooked vs_post_composite + fs_post_stack pair (or a game pass built from
            // the Shaders/3d/post/*.sh includes, which reads the same uniforms) (not owned; must outlive
            // this). Needs a live bgfx context (creates the sampler uniforms). False for
            // null/invalid. Idempotent re-init replaces the previous state.
            bool Init(Dia::Bgfx::ShaderProgram* compositeProgram);
            bool IsInitialised() const { return mInitialised; }

            // Clamps to the sidecar ranges (one warning when anything changed); takes effect on the
            // next Draw, no rebuild.
            void SetComposite(const CompositeParams& params) { mParams = params; ClampCompositeParams(mParams); }
            const CompositeParams& GetComposite() const { return mParams; }

            // Appended after the composite, in order (not owned). STUB until task 5: the pass is
            // stored but not yet invoked. False when the list is full or the pass is null.
            bool AddPass(IPostPass* pass);
            size_t PassCount() const { return mPassCount; }

            // Draws the composite of `scene` into `rect` of the framebuffer bound to
            // kPostCompositeViewId (invalid = backbuffer; the target is assumed to be the scene
            // target's size). Does nothing when not initialised, the scene colour is unusable, or
            // the rect is empty / outside the target. Re-entrant per frame (one quad per call).
            void Draw(const Dia::Graphics3D::Camera3D& camera, const Dia::Bgfx::RenderTarget& scene,
                      const ViewportRect& rect, float timeSeconds);

            // Destroys the sampler uniforms. Call before bgfx::shutdown. Idempotent.
            void Shutdown();

        private:
            Dia::Bgfx::ShaderProgram* mProgram = nullptr;
            uint16_t mSamplerIdx[3] = { UINT16_MAX, UINT16_MAX, UINT16_MAX };
            uint16_t mParamsUniformIdx = UINT16_MAX;
            uint16_t mDepthUniformIdx = UINT16_MAX;
            uint16_t mRectUniformIdx = UINT16_MAX;
            uint16_t mCompositeUniformIdx[kCompositeUniformCount] = { UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX,
                                                                   UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX };
            CompositeParams mParams;
            IPostPass* mPasses[kPostProcessMaxPasses] = {};
            size_t mPassCount = 0;
            bool mInitialised = false;
            bool mWarnedTransientFull = false;
        };
    } // namespace Bgfx3D
} // namespace Dia
