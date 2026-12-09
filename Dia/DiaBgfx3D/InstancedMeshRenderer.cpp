#include "DiaBgfx3D/InstancedMeshRenderer.h"

#include "DiaBgfx3D/InstanceBuffer.h"
#include <DiaObservation/Log/DiaLog.h>
#include <cstring>

namespace Dia
{
    namespace Bgfx3D
    {
        bool ResolveVariantColour(const uint32_t* table, uint32_t tableCount, uint16_t variant, uint32_t& outRgba8)
        {
            if (variant == 0 || table == nullptr || variant >= tableCount)
                return false;
            outRgba8 = table[variant];
            return true;
        }

        InstancedMeshRenderer::~InstancedMeshRenderer()
        {
            for (uint32_t i = 0; i < mEntryCount; ++i)
                delete[] mEntries[i].data;
        }

        int InstancedMeshRenderer::FindEntry(Dia::Core::StringCRC meshId) const
        {
            for (uint32_t i = 0; i < mEntryCount; ++i)
                if (mEntries[i].meshId == meshId)
                    return static_cast<int>(i);
            return -1;
        }

        bool InstancedMeshRenderer::SetStaticInstances(Dia::Core::StringCRC meshId, const MeshInstance* instances, uint32_t count)
        {
            const InstanceSubmitResult r = ValidateInstanceSubmit(instances, count, kMaxInstances);
            if (r == InstanceSubmitResult::NullData || r == InstanceSubmitResult::TooMany)
            {
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer::SetStaticInstances: rejected set for '%s' (%s, count %u); previous set kept",
                    meshId.AsChar(), r == InstanceSubmitResult::TooMany ? "over the cap" : "null data", count);
                return false;
            }

            const int idx = FindEntry(meshId);
            if (r == InstanceSubmitResult::Empty)
            {
                if (idx >= 0)
                {
                    // Remove the entry (swap with last) so MeshIdCount only counts non-empty sets.
                    Entry& e = mEntries[idx];
                    delete[] e.data;
                    --mEntryCount;
                    if (static_cast<uint32_t>(idx) != mEntryCount)
                    {
                        e.meshId = mEntries[mEntryCount].meshId;
                        e.data = mEntries[mEntryCount].data;
                        e.count = mEntries[mEntryCount].count;
                    }
                    mEntries[mEntryCount].data = nullptr;
                    mEntries[mEntryCount].count = 0;
                }
                return true;
            }

            if (idx < 0 && mEntryCount >= kMaxInstancedMeshIds)
            {
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer::SetStaticInstances: too many mesh ids (cap %u); '%s' rejected",
                    kMaxInstancedMeshIds, meshId.AsChar());
                return false;
            }

            MeshInstance* copy = new MeshInstance[count];
            std::memcpy(copy, instances, sizeof(MeshInstance) * count);

            Entry& e = (idx >= 0) ? mEntries[idx] : mEntries[mEntryCount++];
            delete[] e.data;
            e.meshId = meshId;
            e.data = copy;
            e.count = count;
            return true;
        }

        uint32_t InstancedMeshRenderer::StaticCount(Dia::Core::StringCRC meshId) const
        {
            const int idx = FindEntry(meshId);
            return idx >= 0 ? mEntries[idx].count : 0;
        }

        bool InstancedMeshRenderer::SetVariantColours(const uint32_t* rgba8, uint32_t count)
        {
            if ((rgba8 == nullptr && count > 0) || count > kMaxMeshVariants)
            {
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer::SetVariantColours: rejected table (%s, count %u); previous table kept",
                    count > kMaxMeshVariants ? "over the cap" : "null data", count);
                return false;
            }
            if (count > 0)
                std::memcpy(mVariantColours, rgba8, sizeof(uint32_t) * count);
            mVariantCount = count;
            return true;
        }
    } // namespace Bgfx3D
} // namespace Dia
