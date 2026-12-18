////////////////////////////////////////////////////////////////////////////////
// Filename: SceneTargetPresent.h
//
// Policy-free full-screen blit: "draw texture X to the framebuffer bound to view V".
// Canvas3D uses it to put the scene RenderTarget's colour onto the backbuffer; a game
// that runs its own post chain disables that with Canvas3D::SetPresentSceneTarget(false).
//
// No bgfx types in this header (RB-006).
//
// Sampling: clamp + POINT (not linear), so a same-size copy is bit-exact and an integer
// upscale shows no blur. Shader: the existing cooked vs_sprite/fs_sprite pair (a textured
// quad; vertex colour white), so no new shader is authored.
//
// View ordering (see BuildScenePresentViewRemap): the present view (9) is drawn after the
// scene views 0-3 and before the entity view 4. bgfx::setViewOrder(start, num, remap) maps
// draw position (start + i) -> view remap[i]. The base Canvas already uses it for views
// 4..8 when a CellField renderer exists; the present range 4..9 is contiguous with that,
// so Canvas3D applies ONE setViewOrder over 4..9 (overwriting the base's 4..8 write) with
// the permutations below. Views 0-3 keep their natural order.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace Dia { namespace Bgfx { class ShaderProgram; } }

namespace Dia
{
    namespace Bgfx3D
    {
        // Views: 0 bg-clear, 1 shadow, 2 mesh, 3 debug3D, 4 entity, 5 debug2D, 6 UI, 7 ImGui,
        // 8 CellField (base Canvas), 9 scene present.
        constexpr uint16_t kScenePresentViewId = 9;

        // Feature D: the post stack's composite-to-intermediate view (used only while an IPostPass is
        // registered). One bgfx view has one framebuffer, so it cannot share view 9. BuildViewOrder places it
        // after every layer / post view and directly before the 4..9 tail, so it renders before view 9 (whose
        // passes sample its output) and before the UI views.
        constexpr uint16_t kPostStackIntermediateViewId = 22;

        constexpr uint16_t kScenePresentOrderStart = 4;
        constexpr size_t   kScenePresentOrderCount = 6; // views 4..9

        // Remap for bgfx::setViewOrder(kScenePresentOrderStart, kScenePresentOrderCount, ...).
        //   present + cellField : 9, 4, 8, 5, 6, 7  (present, entity, cellfield, debug, UI, ImGui)
        //   present only        : 9, 4, 5, 6, 7, 8
        //   cellField only      : 4, 8, 5, 6, 7, 9  (identical to the base Canvas order; 9 unused)
        //   neither             : 4, 5, 6, 7, 8, 9  (identity)
        // Always a permutation of [4, 10).
        inline std::array<uint16_t, kScenePresentOrderCount> BuildScenePresentViewRemap(bool presentActive, bool hasCellField)
        {
            if (presentActive)
            {
                return hasCellField ? std::array<uint16_t, kScenePresentOrderCount>{ 9, 4, 8, 5, 6, 7 }
                                    : std::array<uint16_t, kScenePresentOrderCount>{ 9, 4, 5, 6, 7, 8 };
            }
            return hasCellField ? std::array<uint16_t, kScenePresentOrderCount>{ 4, 8, 5, 6, 7, 9 }
                                : std::array<uint16_t, kScenePresentOrderCount>{ 4, 5, 6, 7, 8, 9 };
        }

        // Whether Canvas3D submits the present pass this frame. With no usable scene target nothing
        // is ever submitted (AC 1: no change for games that do not set a target).
        inline bool ShouldPresentSceneTarget(bool hasEffectiveTarget, bool presentEnabled, bool presentInitialised)
        {
            return hasEffectiveTarget && presentEnabled && presentInitialised;
        }

        class SceneTargetPresent
        {
        public:
            SceneTargetPresent() = default;
            ~SceneTargetPresent();

            SceneTargetPresent(const SceneTargetPresent&) = delete;
            SceneTargetPresent& operator=(const SceneTargetPresent&) = delete;

            // `blitProgram` is the cooked vs_sprite/fs_sprite pair (not owned; must outlive this).
            // Needs a live bgfx context (creates the sampler uniform). False for null/invalid.
            bool Init(Dia::Bgfx::ShaderProgram* blitProgram);

            bool IsInitialised() const { return mInitialised; }

            // Draws `colourTextureIdx` stretched over a (0,0,width,height) rect of `viewId`'s
            // framebuffer (bind that with bgfx::setViewFrameBuffer first; invalid = backbuffer).
            // No depth, blend or culling. Re-entrant per frame (one quad per call).
            // Does nothing when not initialised, the texture index is invalid, or size is 0.
            void Submit(uint16_t viewId, uint16_t colourTextureIdx, uint16_t width, uint16_t height);

            // Destroys the sampler uniform. Call before bgfx::shutdown. Idempotent.
            void Shutdown();

        private:
            Dia::Bgfx::ShaderProgram* mProgram = nullptr;
            uint16_t mSamplerIdx = UINT16_MAX; // bgfx uniform handle index
            bool mInitialised = false;
            bool mWarnedTransientFull = false;  // log the dropped-present warning once
        };
    } // namespace Bgfx3D
} // namespace Dia
