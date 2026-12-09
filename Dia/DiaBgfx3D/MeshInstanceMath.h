////////////////////////////////////////////////////////////////////////////////
// Filename: MeshInstanceMath.h
//
// CPU reference of the Instanced Meshes vertex maths (Shaders/3d/vs_mesh_instanced.sc). Unit-tested
// twin: it verifies the maths, NOT the shader text. Keep both in step.
// Convention: model = T(x,y,z) * Ry(yaw) * S(scale); Ry is right-handed about +Y:
//   x' = x*cos(yaw) + z*sin(yaw),  z' = -x*sin(yaw) + z*cos(yaw).
// No bgfx types (RB-006); no STL (PD-004).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaBgfx3D/MeshInstance.h>

#include <cstdint>

namespace Dia
{
    namespace Bgfx3D
    {
        // out = T * Ry(yaw) * S(scale) * (lx, ly, lz).
        void InstanceTransformPoint(const MeshInstance& inst, float lx, float ly, float lz, float out[3]);

        // out = normalize(Ry(yaw) * (nx, ny, nz)). Scale and translation are ignored (uniform scale).
        void InstanceTransformNormal(const MeshInstance& inst, float nx, float ny, float nz, float out[3]);

        // RGBA8 word: r = bits 0-7, g = 8-15, b = 16-23, a = 24-31; out is 0..1.
        void UnpackTint(uint32_t rgba8, float out[4]);

        // out = vertexColour * UnpackTint(tint), per channel (alpha included).
        void MultiplyTint(const float vertexColour[4], uint32_t tint, float out[4]);
    } // namespace Bgfx3D
} // namespace Dia
