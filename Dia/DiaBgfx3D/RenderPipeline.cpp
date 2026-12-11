////////////////////////////////////////////////////////////////////////////////
// Filename: RenderPipeline.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/RenderPipeline.h"
#include "DiaBgfx3D/SceneTargetPresent.h"

#include <DiaCore/Json/external/json/json.h>
#include <DiaObservation/Log/DiaLog.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace Dia
{
    namespace Bgfx3D
    {
        namespace
        {
            constexpr uint8_t kEmptySlot = 0xFF;
            const char* const kOpaque = "opaque";
            const char* const kUi = "ui";
        }

        void RenderPipeline::SetDefault()
        {
            struct Def { const char* name; uint16_t view; };
            static const Def kDefaults[] =
            {
                { "shadow",      1 },
                { "opaque",      2 },
                { "decal",       10 },
                { "cutout",      11 },
                { "particles",   12 },
                { "translucent", 13 },
                { "post",        14 },
                { "debug3d",     3 },
                { "ui",          6 },
            };
            mPassCount = 0;
            mParamCount = 0;
            for (bool& e : mPassEnabled) e = false;
            mSceneTarget = PipelineSceneTargetConfig();
            mLayerCount = sizeof(kDefaults) / sizeof(kDefaults[0]);
            for (size_t i = 0; i < mLayerCount; ++i)
            {
                mLayerNames[i]   = Dia::Core::StringCRC(kDefaults[i].name);
                mLayerViewIds[i] = kDefaults[i].view;
            }
            RebuildLookup();
        }

        bool ResolvePipelineInput(const char* name, PipelineInputKind& out)
        {
            struct Entry { const char* name; PipelineInputKind kind; };
            static const Entry kInputs[] =
            {
                { "scene.colour", PipelineInputKind::SceneColour },
                { "scene.depth",  PipelineInputKind::SceneDepth },
                { "prev",         PipelineInputKind::Prev },
            };
            if (name == nullptr)
                return false;
            for (const Entry& e : kInputs)
            {
                if (strcmp(e.name, name) == 0)
                {
                    out = e.kind;
                    return true;
                }
            }
            return false;
        }

        bool IsKnownPostProgram(Dia::Core::StringCRC program)
        {
            static const char* const kPrograms[] = { "post/composite", kPostStackProgramName };
            for (const char* p : kPrograms)
                if (Dia::Core::StringCRC(p) == program)
                    return true;
            return false;
        }

        bool RenderPipeline::LoadFromFile(const char* assetPath)
        {
            if (assetPath == nullptr || assetPath[0] == '\0')
            {
                DIA_LOG_ERROR("BGFX", "RenderPipeline: no pipeline file path given; keeping previous pipeline");
                return false;
            }
            FILE* f = fopen(assetPath, "rb");
            if (f == nullptr)
            {
                DIA_LOG_ERROR("BGFX", "RenderPipeline: cannot open '%s'; keeping previous pipeline", assetPath);
                return false;
            }
            std::string text;
            char buf[1024];
            size_t n;
            while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
                text.append(buf, n);
            fclose(f);
            return LoadFromString(text.c_str());
        }

        bool RenderPipeline::LoadFromString(const char* json)
        {
            auto fail = [](const char* fmt, const char* a = "", const char* b = "")
            {
                DIA_LOG_ERROR("BGFX", fmt, a, b);
                return false;
            };
            if (json == nullptr)
                return fail("RenderPipeline: null pipeline text; keeping previous pipeline");

            Json::Value root;
            Json::Reader reader;
            if (!reader.parse(json, root) || !root.isObject())
                return fail("RenderPipeline: pipeline file is not a valid JSON object; keeping previous pipeline");

            // Parse and validate into a temporary; commit only when everything is good.
            RenderPipeline next;
            if (!root.isMember("layers") || !root["layers"].isArray())
                return fail("RenderPipeline: 'layers' must be an array of layer names; keeping previous pipeline");

            const Json::Value& layers = root["layers"];
            if (layers.size() > kRenderPipelineMaxLayers)
                return fail("RenderPipeline: too many layers (max %s); keeping previous pipeline",
                            std::to_string(kRenderPipelineMaxLayers).c_str());

            // View ids stay with their layer name (the default map).
            RenderPipeline defaults;
            next.mLayerCount = 0;
            for (Json::ArrayIndex i = 0; i < layers.size(); ++i)
            {
                if (!layers[i].isString())
                    return fail("RenderPipeline: layer entries must be strings; keeping previous pipeline");
                const std::string name = layers[i].asString();
                const Dia::Core::StringCRC crc(name.c_str());
                for (size_t j = 0; j < next.mLayerCount; ++j)
                    if (next.mLayerNames[j] == crc)
                        return fail("RenderPipeline: duplicate layer '%s'; keeping previous pipeline", name.c_str());
                if (!defaults.HasLayer(crc))
                    return fail("RenderPipeline: unknown layer '%s' (v1 supports only the built-in layer names "
                                "shadow, opaque, decal, cutout, particles, translucent, post, debug3d, ui, because "
                                "views are limited to 0..14); keeping previous pipeline", name.c_str());
                next.mLayerNames[next.mLayerCount] = crc;
                next.mLayerViewIds[next.mLayerCount] = defaults.ViewIdForLayer(crc);
                ++next.mLayerCount;
            }
            next.RebuildLookup();
            for (int present = 0; present < 2; ++present)
            {
                for (int cell = 0; cell < 2; ++cell)
                {
                    if (!IsCompleteViewOrder(next.BuildViewOrder(present != 0, cell != 0)))
                        return fail("RenderPipeline: layer list leaves a view out of the draw order (every built-in "
                                    "layer must appear exactly once); keeping previous pipeline");
                }
            }

            next.mSceneTarget = PipelineSceneTargetConfig();
            if (root.isMember("sceneTarget"))
            {
                const Json::Value& st = root["sceneTarget"];
                if (!st.isObject())
                    return fail("RenderPipeline: 'sceneTarget' must be an object; keeping previous pipeline");
                if (st.isMember("hdr"))
                {
                    if (!st["hdr"].isBool())
                        return fail("RenderPipeline: 'sceneTarget.hdr' must be a bool; keeping previous pipeline");
                    next.mSceneTarget.hdr = st["hdr"].asBool();
                }
                if (st.isMember("sampleDepth"))
                {
                    if (!st["sampleDepth"].isBool())
                        return fail("RenderPipeline: 'sceneTarget.sampleDepth' must be a bool; keeping previous pipeline");
                    next.mSceneTarget.sampleDepth = st["sampleDepth"].asBool();
                }
            }

            next.mParamCount = 0;
            if (root.isMember("paramSets"))
            {
                const Json::Value& sets = root["paramSets"];
                if (!sets.isObject())
                    return fail("RenderPipeline: 'paramSets' must be an object; keeping previous pipeline");
                if (sets.size() > kRenderPipelineMaxParamSets)
                    return fail("RenderPipeline: too many paramSets (max %s); keeping previous pipeline",
                                std::to_string(kRenderPipelineMaxParamSets).c_str());
                for (const std::string& name : sets.getMemberNames())
                {
                    const Json::Value& v = sets[name];
                    if (!v.isObject())
                        return fail("RenderPipeline: paramSet '%s' must be an object; keeping previous pipeline", name.c_str());
                    PostCompositeParams values;
                    if (v.isMember("exposure"))
                    {
                        if (!v["exposure"].isNumeric())
                            return fail("RenderPipeline: paramSet '%s' exposure must be a number; keeping previous pipeline", name.c_str());
                        values.exposure = v["exposure"].asFloat();
                    }
                    next.mParamNames[next.mParamCount] = Dia::Core::StringCRC(name.c_str());
                    next.mParamValues[next.mParamCount] = values;
                    ++next.mParamCount;
                }
            }

            next.mPassCount = 0;
            if (root.isMember("passes"))
            {
                const Json::Value& passes = root["passes"];
                if (!passes.isArray())
                    return fail("RenderPipeline: 'passes' must be an array; keeping previous pipeline");
                if (passes.size() > kRenderPipelineMaxPasses)
                    return fail("RenderPipeline: too many passes (max %s); keeping previous pipeline",
                                std::to_string(kRenderPipelineMaxPasses).c_str());
                for (Json::ArrayIndex i = 0; i < passes.size(); ++i)
                {
                    const Json::Value& p = passes[i];
                    if (!p.isObject() || !p["id"].isString() || !p["program"].isString())
                        return fail("RenderPipeline: each pass needs string 'id' and 'program'; keeping previous pipeline");
                    PipelinePass& out = next.mPasses[next.mPassCount];
                    out = PipelinePass();
                    const std::string id = p["id"].asString();
                    const std::string program = p["program"].asString();
                    out.id = Dia::Core::StringCRC(id.c_str());
                    out.program = Dia::Core::StringCRC(program.c_str());
                    if (!IsKnownPostProgram(out.program))
                        return fail("RenderPipeline: pass '%s' uses unknown program '%s'; keeping previous pipeline",
                                    id.c_str(), program.c_str());
                    if (p.isMember("params"))
                    {
                        if (!p["params"].isString())
                            return fail("RenderPipeline: pass 'params' must be a string; keeping previous pipeline");
                        const std::string paramsName = p["params"].asString();
                        if (!paramsName.empty())
                        {
                            out.params = Dia::Core::StringCRC(paramsName.c_str());
                            bool declared = false;
                            for (size_t s = 0; s < next.mParamCount; ++s)
                                declared = declared || next.mParamNames[s] == out.params;
                            if (!declared)
                                return fail("RenderPipeline: pass '%s' uses undeclared params set '%s' (declare it under 'paramSets'); keeping previous pipeline",
                                            id.c_str(), paramsName.c_str());
                        }
                    }
                    if (p.isMember("inputs"))
                    {
                        const Json::Value& ins = p["inputs"];
                        if (!ins.isArray() || ins.size() > kRenderPipelineMaxPassInputs)
                            return fail("RenderPipeline: pass '%s' inputs must be an array of at most 4 names; keeping previous pipeline",
                                        id.c_str());
                        for (Json::ArrayIndex k = 0; k < ins.size(); ++k)
                        {
                            const std::string inName = ins[k].isString() ? ins[k].asString() : std::string();
                            PipelineInputKind kind;
                            if (!ResolvePipelineInput(inName.c_str(), kind))
                                return fail("RenderPipeline: pass '%s' has unknown input '%s' (known: scene.colour, scene.depth, prev); keeping previous pipeline",
                                            id.c_str(), inName.c_str());
                            out.inputs[out.inputCount++] = kind;
                        }
                    }
                    ++next.mPassCount;
                }
            }

            // Commit.
            mLayerCount = next.mLayerCount;
            for (size_t i = 0; i < mLayerCount; ++i)
            {
                mLayerNames[i] = next.mLayerNames[i];
                mLayerViewIds[i] = next.mLayerViewIds[i];
            }
            mPassCount = next.mPassCount;
            for (size_t i = 0; i < mPassCount; ++i)
            {
                mPasses[i] = next.mPasses[i];
                mPassEnabled[i] = true;
            }
            mSceneTarget = next.mSceneTarget;
            mParamCount = next.mParamCount;
            for (size_t i = 0; i < mParamCount; ++i)
            {
                mParamNames[i] = next.mParamNames[i];
                mParamValues[i] = next.mParamValues[i];
            }
            RebuildLookup();
            mWarnedUnknown = false;
            return true;
        }

        bool RenderPipeline::SetPassEnabled(Dia::Core::StringCRC passId, bool enabled)
        {
            for (size_t i = 0; i < mPassCount; ++i)
            {
                if (mPasses[i].id == passId)
                {
                    mPassEnabled[i] = enabled;
                    return true;
                }
            }
            return false;
        }

        bool RenderPipeline::IsPassEnabled(Dia::Core::StringCRC passId) const
        {
            for (size_t i = 0; i < mPassCount; ++i)
                if (mPasses[i].id == passId)
                    return mPassEnabled[i];
            return false;
        }

        bool RenderPipeline::SetPassParams(Dia::Core::StringCRC setName, const PostCompositeParams& values)
        {
            for (size_t i = 0; i < mParamCount; ++i)
            {
                if (mParamNames[i] == setName)
                {
                    mParamValues[i] = values;
                    return true;
                }
            }
            return false;
        }

        bool RenderPipeline::IsPostStackEnabled() const
        {
            const Dia::Core::StringCRC stack(kPostStackProgramName);
            bool listed = false;
            for (size_t i = 0; i < mPassCount; ++i)
            {
                if (mPasses[i].program != stack)
                    continue;
                listed = true;
                if (mPassEnabled[i])
                    return true;
            }
            return !listed;
        }

        PostPlan RenderPipeline::BuildPostPlan(bool hasSceneTarget, bool sceneDepthSampleable) const
        {
            PostPlan plan;
            if (!hasSceneTarget)
                return plan;

            const uint16_t postView = ViewIdForLayer(Dia::Core::StringCRC("post"));
            PostSource prev = PostSource::SceneColour;
            for (size_t i = 0; i < mPassCount; ++i)
            {
                if (!mPassEnabled[i] || mPasses[i].program == Dia::Core::StringCRC(kPostStackProgramName))
                    continue;
                const size_t k = plan.stepCount;
                PostStep& step = plan.steps[k];
                step = PostStep();
                step.passIndex = i;
                step.program = mPasses[i].program;
                step.viewId = (k == 0) ? postView : static_cast<uint16_t>(kPipelinePostExtraFirstViewId + k - 1);
                for (size_t s = 0; s < mParamCount; ++s)
                    if (mParamNames[s] == mPasses[i].params)
                        step.params = mParamValues[s];
                step.target = (k % 2 == 0) ? PostSource::PingA : PostSource::PingB;
                for (uint8_t n = 0; n < mPasses[i].inputCount; ++n)
                {
                    PostStepInput in;
                    in.kind = mPasses[i].inputs[n];
                    if (in.kind == PipelineInputKind::SceneDepth)
                    {
                        if (!sceneDepthSampleable)
                            continue;
                        in.source = PostSource::SceneDepth;
                    }
                    else
                        in.source = (in.kind == PipelineInputKind::Prev) ? prev : PostSource::SceneColour;
                    step.inputs[step.inputCount++] = in;
                }
                prev = step.target;
                ++plan.stepCount;
            }
            plan.presentSource = prev;
            return plan;
        }

        void RenderPipeline::RebuildLookup()
        {
            for (size_t i = 0; i < kRenderPipelineLookupSize; ++i)
                mLookup[i] = kEmptySlot;
            mMaxProbe = 0;
            const size_t mask = kRenderPipelineLookupSize - 1;
            for (size_t i = 0; i < mLayerCount; ++i)
            {
                size_t slot = static_cast<size_t>(mLayerNames[i].Value()) & mask;
                size_t probe = 1;
                while (mLookup[slot] != kEmptySlot)
                {
                    slot = (slot + 1) & mask;
                    ++probe;
                }
                mLookup[slot] = static_cast<uint8_t>(i);
                if (probe > mMaxProbe)
                    mMaxProbe = probe;
            }
        }

        bool RenderPipeline::HasLayer(Dia::Core::StringCRC layer) const
        {
            const size_t mask = kRenderPipelineLookupSize - 1;
            size_t slot = static_cast<size_t>(layer.Value()) & mask;
            for (size_t probe = 0; probe < mMaxProbe; ++probe)
            {
                const uint8_t idx = mLookup[slot];
                if (idx == kEmptySlot)
                    return false;
                if (mLayerNames[idx] == layer)
                    return true;
                slot = (slot + 1) & mask;
            }
            return false;
        }

        uint16_t RenderPipeline::ViewIdForLayer(Dia::Core::StringCRC layer) const
        {
            const size_t mask = kRenderPipelineLookupSize - 1;
            size_t slot = static_cast<size_t>(layer.Value()) & mask;
            for (size_t probe = 0; probe < mMaxProbe; ++probe)
            {
                const uint8_t idx = mLookup[slot];
                if (idx == kEmptySlot)
                    break;
                if (mLayerNames[idx] == layer)
                    return mLayerViewIds[idx];
                slot = (slot + 1) & mask;
            }

            if (!mWarnedUnknown)
            {
                mWarnedUnknown = true;
                DIA_LOG_WARNING("BGFX", "RenderPipeline: unknown layer '%s', falling back to opaque", layer.AsChar());
            }
            const Dia::Core::StringCRC opaque(kOpaque);
            if (layer == opaque)
                return 2; // opaque missing from a custom list: keep today's mesh view
            return ViewIdForLayer(opaque);
        }

        bool RenderPipeline::SwapLayers(Dia::Core::StringCRC a, Dia::Core::StringCRC b)
        {
            size_t ia = mLayerCount, ib = mLayerCount;
            for (size_t i = 0; i < mLayerCount; ++i)
            {
                if (mLayerNames[i] == a) ia = i;
                if (mLayerNames[i] == b) ib = i;
            }
            if (ia == mLayerCount || ib == mLayerCount)
                return false;
            const Dia::Core::StringCRC n = mLayerNames[ia];
            mLayerNames[ia] = mLayerNames[ib];
            mLayerNames[ib] = n;
            const uint16_t v = mLayerViewIds[ia];
            mLayerViewIds[ia] = mLayerViewIds[ib];
            mLayerViewIds[ib] = v;
            RebuildLookup();
            return true;
        }

        bool IsCompleteViewOrder(const ViewOrder& order)
        {
            bool seen[kViewOrderCount] = {};
            for (size_t i = 0; i < kViewOrderCount; ++i)
            {
                const uint16_t id = order.ids[i];
                if (id < kViewOrderStart || id >= kViewOrderStart + kViewOrderCount || seen[id - kViewOrderStart])
                    return false;
                seen[id - kViewOrderStart] = true;
            }
            return true;
        }

        ViewOrder RenderPipeline::BuildViewOrder(bool presentActive, bool hasCellField) const
        {
            ViewOrder out{};
            size_t pos = 0;
            out.ids[pos++] = kPipelineBgClearViewId;

            const Dia::Core::StringCRC ui(kUi);
            const Dia::Core::StringCRC post("post");
            for (size_t i = 0; i < mLayerCount && pos < kViewOrderCount; ++i)
            {
                if (mLayerNames[i] == ui)
                    continue; // base Canvas views 4..9 follow below
                out.ids[pos++] = mLayerViewIds[i];
                if (mLayerNames[i] == post)
                {
                    for (size_t k = 0; k + 1 < kRenderPipelineMaxPasses && pos < kViewOrderCount; ++k)
                        out.ids[pos++] = static_cast<uint16_t>(kPipelinePostExtraFirstViewId + k);
                }
            }

            // The post stack's intermediate composite view: after every layer, before the 4..9 tail.
            if (pos < kViewOrderCount)
                out.ids[pos++] = kPostStackIntermediateViewId;

            // Views 4..9 keep their existing order (entity, cellfield, debug2D, UI, ImGui, present).
            const auto tail = BuildScenePresentViewRemap(presentActive, hasCellField);
            for (size_t i = 0; i < kScenePresentOrderCount && pos < kViewOrderCount; ++i)
                out.ids[pos++] = tail[i];
            return out;
        }
    } // namespace Bgfx3D
} // namespace Dia
