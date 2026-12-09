////////////////////////////////////////////////////////////////////////////////
// Filename: InstancedMeshRenderer.h
//
// Instanced Meshes (Feature G). Task 1 scope: CPU-side bookkeeping only, bgfx-free so it is
// unit-testable. SetStaticInstances validates (ValidateInstanceSubmit) and keeps a CPU copy of
// the set per mesh id; the GPU upload through InstanceBuffer, the dynamic path and Draw arrive
// in later tasks. A rejected call logs on channel BGFX and keeps the previous set.
//
// Variant table: caller-set RGBA8 colour overrides indexed by MeshInstance::variant. Variant 0
// is the base material; an out-of-range variant also means "use base".
//
// No bgfx types (RB-006); no STL (PD-004); no singletons.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include "DiaBgfx3D/MeshInstance.h"
#include <DiaCore/CRC/StringCRC.h>
#include <cstdint>

namespace Dia
{
    namespace Bgfx3D
    {
        constexpr uint32_t kMaxInstancedMeshIds = 64;
        constexpr uint32_t kMaxMeshVariants = 64;

        // False (use the base material) when variant == 0 or variant >= tableCount (or the table
        // is null/empty); true with the override colour in outRgba8 otherwise.
        bool ResolveVariantColour(const uint32_t* table, uint32_t tableCount, uint16_t variant, uint32_t& outRgba8);

        class InstancedMeshRenderer
        {
        public:
            InstancedMeshRenderer() = default;
            ~InstancedMeshRenderer();
            InstancedMeshRenderer(const InstancedMeshRenderer&) = delete;
            InstancedMeshRenderer& operator=(const InstancedMeshRenderer&) = delete;

            // Replaces the static set for meshId. count 0 clears it (true). Null data with count > 0,
            // count > kMaxInstances, or a new id beyond kMaxInstancedMeshIds: false + warning, previous
            // set unchanged.
            bool SetStaticInstances(Dia::Core::StringCRC meshId, const MeshInstance* instances, uint32_t count);

            uint32_t StaticCount(Dia::Core::StringCRC meshId) const; // 0 when unknown
            uint32_t MeshIdCount() const { return mEntryCount; }     // ids with a non-empty static set

            // Replaces the variant colour table. count 0 clears it (true). Null with count > 0 or
            // count > kMaxMeshVariants: false + warning, previous table stays.
            bool SetVariantColours(const uint32_t* rgba8, uint32_t count);
            uint32_t VariantCount() const { return mVariantCount; }
            const uint32_t* VariantTable() const { return mVariantColours; }

        private:
            struct Entry
            {
                Dia::Core::StringCRC meshId;
                MeshInstance*        data = nullptr;
                uint32_t             count = 0;
            };

            int FindEntry(Dia::Core::StringCRC meshId) const;

            Entry    mEntries[kMaxInstancedMeshIds];
            uint32_t mEntryCount = 0;
            uint32_t mVariantColours[kMaxMeshVariants] = {};
            uint32_t mVariantCount = 0;
        };
    } // namespace Bgfx3D
} // namespace Dia
