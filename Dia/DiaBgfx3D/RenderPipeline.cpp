////////////////////////////////////////////////////////////////////////////////
// Filename: RenderPipeline.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/RenderPipeline.h"
#include "DiaBgfx3D/SceneTargetPresent.h"

#include <DiaObservation/Log/DiaLog.h>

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
            mLayerCount = sizeof(kDefaults) / sizeof(kDefaults[0]);
            for (size_t i = 0; i < mLayerCount; ++i)
            {
                mLayerNames[i]   = Dia::Core::StringCRC(kDefaults[i].name);
                mLayerViewIds[i] = kDefaults[i].view;
            }
            RebuildLookup();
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
                DIA_LOG_WARNING("DiaBgfx3D", "RenderPipeline: unknown layer '%s', falling back to opaque", layer.AsChar());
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
            for (size_t i = 0; i < mLayerCount && pos < kViewOrderCount; ++i)
            {
                if (mLayerNames[i] == ui)
                    continue; // base Canvas views 4..9 follow below
                out.ids[pos++] = mLayerViewIds[i];
            }

            // Views 4..9 keep their existing order (entity, cellfield, debug2D, UI, ImGui, present).
            const auto tail = BuildScenePresentViewRemap(presentActive, hasCellField);
            for (size_t i = 0; i < kScenePresentOrderCount && pos < kViewOrderCount; ++i)
                out.ids[pos++] = tail[i];
            return out;
        }
    } // namespace Bgfx3D
} // namespace Dia
