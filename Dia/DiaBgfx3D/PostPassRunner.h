////////////////////////////////////////////////////////////////////////////////
// Filename: PostPassRunner.h
//
// GPU executor for a PostPlan (see RenderPipeline::BuildPostPlan): submits one full-screen
// pass per step into two owned ping-pong render targets and reports which texture holds the
// final image. Linear and minimal: no dependency analysis, no resource aliasing.
//
// Sampler stages bound for every step (a shader samples whichever it needs):
//   0 s_sceneColour, 1 s_sceneDepth (only when the scene target has sampleable depth), 2 s_prev.
// Uniform u_postParams (vec4): x = PostCompositeParams::exposure, uploaded for every step every frame.
// "prev" is the previous step's output, or the scene colour for the first step.
//
// No bgfx types in this header (RB-006); no STL (PD-004).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaCore/CRC/StringCRC.h>
#include <cstdint>

namespace Dia { namespace Bgfx { class ShaderProgram; } }

namespace Dia
{
    namespace Bgfx3D
    {
        constexpr size_t kPostPassMaxPrograms = 8;

        class PostPassRunner
        {
        public:
            PostPassRunner() = default;
            ~PostPassRunner() = default;
            PostPassRunner(const PostPassRunner&) = delete;
            PostPassRunner& operator=(const PostPassRunner&) = delete;

            // Needs a live bgfx context (creates sampler uniforms). Idempotent.
            bool Init();

            // Maps a pipeline program name (e.g. "post/composite") to a loaded program (not
            // owned; must outlive this). False when the table is full or the program is null.
            bool RegisterProgram(Dia::Core::StringCRC name, Dia::Bgfx::ShaderProgram* program);

            // Runs `plan` against `sceneTarget` (size w x h). Returns the colour texture index
            // to present, or UINT16_MAX when nothing ran / a step could not be submitted
            // (logged once) so the caller falls back to the scene colour.
            uint16_t Run(const PostPlan& plan, const Dia::Bgfx::RenderTarget& sceneTarget,
                         uint16_t width, uint16_t height, bool hdr);

            // Number of ping-pong target (re)creations since Init: only size/HDR changes add to it,
            // never a pipeline reload or a parameter change.
            size_t TargetCreateCount() const { return mTargetCreates; }

            // Destroys targets and uniforms. Call before bgfx::shutdown. Idempotent.
            void Shutdown();

        private:
            bool EnsureTargets(uint16_t width, uint16_t height, bool hdr);
            Dia::Bgfx::ShaderProgram* FindProgram(Dia::Core::StringCRC name) const;

            Dia::Bgfx::RenderTarget mPing[2];
            bool     mPingHdr = false;
            uint16_t mSamplerIdx[3] = { UINT16_MAX, UINT16_MAX, UINT16_MAX };
            uint16_t mParamsUniformIdx = UINT16_MAX; // vec4 u_postParams (x = exposure), set per step each frame
            size_t   mTargetCreates = 0;
            Dia::Core::StringCRC mProgramNames[kPostPassMaxPrograms];
            Dia::Bgfx::ShaderProgram* mPrograms[kPostPassMaxPrograms] = {};
            size_t   mProgramCount = 0;
            bool     mInitialised = false;
            bool     mWarned = false;
        };
    } // namespace Bgfx3D
} // namespace Dia
