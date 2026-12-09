////////////////////////////////////////////////////////////////////////////////
// Filename: MeshInstance.h
//
// Per-instance record for Instanced Meshes (Feature G). 32 bytes: 8 x 4-byte words
// (x,y,z,scale | yaw,tint,variant|flags | reserved pad); bgfx needs a stride that is a multiple of 16.
// No bgfx types (RB-006); no STL (PD-004).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstddef>
#include <cstdint>

namespace Dia
{
    namespace Bgfx3D
    {
        // MeshInstance::flags is reserved and must be zero. No kMeshFlag* bits are defined yet.

        struct MeshInstance
        {
            float    x, y, z, scale;   // world position, uniform scale
            float    yaw;              // radians about world up
            uint32_t tint;             // RGBA8 multiplier
            uint16_t variant;          // index into the caller-set variant colour table (0 = base material)
            uint16_t flags;            // reserved, zero
            uint32_t reserved;         // padding to 32 (the listed fields total 28), zero
        };

        static_assert(sizeof(MeshInstance) == 32, "MeshInstance must be 32 bytes");
        static_assert(sizeof(MeshInstance) % 16 == 0, "bgfx instance stride must be a multiple of 16");
        static_assert(offsetof(MeshInstance, x) == 0, "x offset");
        static_assert(offsetof(MeshInstance, y) == 4, "y offset");
        static_assert(offsetof(MeshInstance, z) == 8, "z offset");
        static_assert(offsetof(MeshInstance, scale) == 12, "scale offset");
        static_assert(offsetof(MeshInstance, yaw) == 16, "yaw offset");
        static_assert(offsetof(MeshInstance, tint) == 20, "tint offset");
        static_assert(offsetof(MeshInstance, variant) == 24, "variant offset");
        static_assert(offsetof(MeshInstance, flags) == 26, "flags offset");
        static_assert(offsetof(MeshInstance, reserved) == 28, "reserved offset");
    } // namespace Bgfx3D
} // namespace Dia
