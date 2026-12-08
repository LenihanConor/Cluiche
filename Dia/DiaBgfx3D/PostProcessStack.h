////////////////////////////////////////////////////////////////////////////////
// Filename: PostProcessStack.h
//
// Feature D (Post-Process Stack): one full-screen composite over the scene target's colour
// and depth, drawn to the framebuffer bound to the composite view within a viewport rect
// (split-screen safe).
//
// Task 1 scope: the parameter structs (all effects off) and the pass-through composite.
// The effects (tilt-shift, haze, sky, silhouettes, vignette) are tasks 2-5; until then
// CompositeParams is stored but does not change the output (every effect off == identity).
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

            // `compositeProgram` is the cooked vs/fs_post_composite pair (not owned; must outlive
            // this). Needs a live bgfx context (creates the sampler uniforms). False for
            // null/invalid. Idempotent re-init replaces the previous state.
            bool Init(Dia::Bgfx::ShaderProgram* compositeProgram);
            bool IsInitialised() const { return mInitialised; }

            void SetComposite(const CompositeParams& params) { mParams = params; }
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
            CompositeParams mParams;
            IPostPass* mPasses[kPostProcessMaxPasses] = {};
            size_t mPassCount = 0;
            bool mInitialised = false;
            bool mWarnedTransientFull = false;
        };
    } // namespace Bgfx3D
} // namespace Dia
