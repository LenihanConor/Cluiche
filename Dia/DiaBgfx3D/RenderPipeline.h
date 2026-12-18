////////////////////////////////////////////////////////////////////////////////
// Filename: RenderPipeline.h
//
// Ordered list of named render layers -> bgfx view ids + draw order.
// Replaces the view ids that Canvas3D used to hardcode. Renderers already take their
// view id in the constructor, so reordering layers needs no renderer change.
//
// Default layers (draw order): shadow, opaque, decal, cutout, particles, translucent,
// post, debug3d, ui. View ids keep today's values: shadow=1, opaque=2, debug3d=3,
// ui=6 (the Canvas UI view; the base Canvas owns views 4-7). Layers with no view today
// (decal, cutout, particles, translucent, post) get new, empty views 10-14.
//
// The draw order (bgfx::setViewOrder) is a pure function (BuildViewOrder) so it can be
// tested without a GPU. It composes the layer views with the existing scene-present /
// CellField remap of views 4..9 (see SceneTargetPresent.h).
//
// No bgfx types here (RB-006); no STL (PD-004).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaCore/CRC/StringCRC.h>
#include <cstddef>
#include <cstdint>

namespace Dia
{
    namespace Bgfx3D
    {
        // Views 0 (bg clear), 4-9 are not layers; they are placed by BuildViewOrder.
        constexpr uint16_t kPipelineBgClearViewId = 0;
        constexpr uint16_t kPipelineFirstNewViewId = 10;

        constexpr size_t kRenderPipelineMaxLayers = 16;
        constexpr size_t kRenderPipelineLookupSize = 32; // power of two, > 2x max layers

        // Positions 0..22 -> view ids. Covers views 0..22 (see bgfx::setViewOrder); view 22 is the post stack's
        // intermediate composite view (kPostStackIntermediateViewId), placed just before the 4..9 tail.
        constexpr uint16_t kViewOrderStart = 0;
        constexpr size_t   kViewOrderCount = 23;

        // Post passes: pass k (k-th ENABLED pass) draws on a view of its own, because one bgfx view
        // has one framebuffer. Step 0 uses the `post` layer's view (14); steps 1.. use 15..21, which
        // BuildViewOrder places directly after the post layer's view.
        constexpr uint16_t kPipelinePostExtraFirstViewId = 15;

        // Pipeline file (post passes are parsed here; Canvas3D runs the enabled ones via BuildPostPlan).
        constexpr size_t kRenderPipelineMaxPasses = 8;
        constexpr size_t kRenderPipelineMaxPassInputs = 4;

        // Named pass inputs. A resolver maps the file's input name to a kind, so new kinds are
        // new names with no file-format change.
        enum class PipelineInputKind : uint8_t { SceneColour, SceneDepth, Prev };

        // Resolves a file input name ("scene.colour", "scene.depth", "prev"). False when unknown.
        bool ResolvePipelineInput(const char* name, PipelineInputKind& out);

        // Fixed registry of cooked post programs ("post/composite" seeded; later features add more).
        bool IsKnownPostProgram(Dia::Core::StringCRC program);

        // Reserved program name that lets the pipeline file name Feature D's PostProcessStack
        // composite (so the file controls whether it runs). It is NOT a PostPassRunner step:
        // BuildPostPlan leaves it out of the plan, and PostProcessStack stays the executor (the
        // caller asks RenderPipeline::IsPostStackEnabled()).
        const char* const kPostStackProgramName = "post/stack";

        // Max declared pass parameter sets ("paramSets" in the file).
        constexpr size_t kRenderPipelineMaxParamSets = 8;

        // Parameters of the post/composite program. Plain values: DiaBgfx3D has no DiaAttribute
        // dependency, so the application binds its AttributeSet (ParamBinding) to this struct and
        // pushes it with RenderPipeline::SetPassParams each frame. Defaults keep the output unchanged.
        struct PostCompositeParams
        {
            float exposure = 1.0f; // multiplied into the colour
        };

        struct PipelinePass
        {
            Dia::Core::StringCRC id;
            Dia::Core::StringCRC program;
            Dia::Core::StringCRC params; // param set name; stored only
            PipelineInputKind    inputs[kRenderPipelineMaxPassInputs] = {};
            uint8_t              inputCount = 0;
        };

        struct PipelineSceneTargetConfig
        {
            bool hdr = false;
            bool sampleDepth = true;
        };

        // Where a post step reads from / writes to. PingA and PingB are the two intermediate
        // targets the executor owns (alternating, linear: no aliasing or dependency analysis).
        enum class PostSource : uint8_t { SceneColour, SceneDepth, PingA, PingB };

        struct PostStepInput
        {
            PipelineInputKind kind = PipelineInputKind::SceneColour;
            PostSource        source = PostSource::SceneColour;
        };

        struct PostStep
        {
            size_t               passIndex = 0;      // index into PassAt()
            Dia::Core::StringCRC program;
            uint16_t             viewId = 0;
            PostSource           target = PostSource::PingA;
            PostStepInput        inputs[kRenderPipelineMaxPassInputs];
            uint8_t              inputCount = 0;
            PostCompositeParams  params;             // snapshot of the pass's param set (defaults when none)
        };

        // Pure description of what the post layer does this frame (no GPU needed to build it).
        // stepCount == 0: nothing is submitted and presentSource is SceneColour (scene colour
        // reaches the present unchanged). Otherwise presentSource is the last step's target.
        struct PostPlan
        {
            PostStep   steps[kRenderPipelineMaxPasses];
            size_t     stepCount = 0;
            PostSource presentSource = PostSource::SceneColour;
        };

        struct ViewOrder
        {
            uint16_t ids[kViewOrderCount];
        };

        // True when `order` is a permutation of views 0..kViewOrderCount-1 (what bgfx::setViewOrder
        // needs). A view missing from the order would draw in an unexpected position, so Canvas3D
        // logs an error and refuses to apply an incomplete order.
        bool IsCompleteViewOrder(const ViewOrder& order);

        class RenderPipeline
        {
        public:
            RenderPipeline() { SetDefault(); }

            // Resets to the default layer list and view ids.
            void SetDefault();

            // Loads a <game>.renderpipeline.json. False + log on a missing/bad file; the previous
            // pipeline is kept (parse and validate into a temporary, then commit).
            bool LoadFromFile(const char* assetPath);
            bool LoadFromString(const char* json);

            size_t PassCount() const { return mPassCount; }
            const PipelinePass& PassAt(size_t index) const { return mPasses[index]; }
            const PipelineSceneTargetConfig& GetSceneTargetConfig() const { return mSceneTarget; }

            // Runtime enable/disable of a parsed pass. False for an unknown id. All passes are
            // enabled after SetDefault/LoadFromString.
            bool SetPassEnabled(Dia::Core::StringCRC passId, bool enabled);
            bool IsPassEnabled(Dia::Core::StringCRC passId) const; // false for an unknown id

            // Declared pass parameter sets ("paramSets"). A pass's `params` must name one (empty/omitted
            // is allowed). Values start at the file's (or the defaults) and are replaced by SetPassParams.
            size_t ParamSetCount() const { return mParamCount; }
            // Pushes new values for a set; they appear in the next BuildPostPlan (no reload). False when
            // the set is not declared.
            bool SetPassParams(Dia::Core::StringCRC setName, const PostCompositeParams& values);

            // Whether the Feature D post stack composite should run. True when the file lists no
            // "post/stack" pass (default behaviour unchanged); otherwise true only while at least
            // one listed stack pass is enabled (SetPassEnabled toggles it).
            bool IsPostStackEnabled() const;

            // Ordered steps for the enabled passes ("post/stack" passes are not steps). Empty when there is no scene target or no
            // enabled pass. `prev` is the previous step's target (the scene colour for the first
            // step); scene.depth inputs are dropped when the target has no sampleable depth.
            PostPlan BuildPostPlan(bool hasSceneTarget, bool sceneDepthSampleable) const;

            // View id of a layer. Unknown names log once and fall back to `opaque`.
            // O(1): a precomputed open-addressing table, built in SetDefault / SwapLayers.
            uint16_t ViewIdForLayer(Dia::Core::StringCRC layer) const;

            // True when `layer` is a known layer name.
            bool HasLayer(Dia::Core::StringCRC layer) const;

            size_t LayerCount() const { return mLayerCount; }
            Dia::Core::StringCRC LayerNameAt(size_t orderIndex) const { return mLayerNames[orderIndex]; }

            // In-code reorder seam: swaps two layers' positions in the draw order (view ids stay
            // with their layer). False when either name is unknown.
            bool SwapLayers(Dia::Core::StringCRC a, Dia::Core::StringCRC b);

            // Draw order for bgfx::setViewOrder(kViewOrderStart, kViewOrderCount, ids):
            // bg clear, then each layer's view in list order (ui excluded: the base Canvas
            // views 4..9 follow, ordered by BuildScenePresentViewRemap).
            ViewOrder BuildViewOrder(bool presentActive, bool hasCellField) const;

            // Lookup structure, exposed for the O(1) check (AC7): worst probe length of any
            // layer, fixed at build time. Never grows after setup.
            size_t LookupTableSize() const { return kRenderPipelineLookupSize; }
            size_t MaxProbeLength() const { return mMaxProbe; }

        private:
            void RebuildLookup();

            Dia::Core::StringCRC mLayerNames[kRenderPipelineMaxLayers];
            uint16_t mLayerViewIds[kRenderPipelineMaxLayers]; // by order index
            size_t   mLayerCount = 0;

            PipelinePass mPasses[kRenderPipelineMaxPasses];
            bool         mPassEnabled[kRenderPipelineMaxPasses] = {};
            size_t       mPassCount = 0;
            PipelineSceneTargetConfig mSceneTarget;
            Dia::Core::StringCRC mParamNames[kRenderPipelineMaxParamSets];
            PostCompositeParams  mParamValues[kRenderPipelineMaxParamSets];
            size_t               mParamCount = 0;

            // Open-addressing table: slot -> order index (0xFF = empty), keyed by crc value.
            uint8_t  mLookup[kRenderPipelineLookupSize];
            size_t   mMaxProbe = 0;
            mutable bool mWarnedUnknown = false;
        };
    } // namespace Bgfx3D
} // namespace Dia
