////////////////////////////////////////////////////////////////////////////////
// Filename: MeshInstanceMath.cpp
//
// CPU reference of the Instanced Meshes vertex maths. Mirrors vs_mesh_instanced.sc; change them together.
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/MeshInstanceMath.h"

#include <cmath>

namespace Dia
{
    namespace Bgfx3D
    {
        void InstanceTransformPoint(const MeshInstance& inst, float lx, float ly, float lz, float out[3])
        {
            const float c = std::cos(inst.yaw);
            const float s = std::sin(inst.yaw);
            const float sx = lx * inst.scale;
            const float sy = ly * inst.scale;
            const float sz = lz * inst.scale;
            out[0] = inst.x + sx * c + sz * s;
            out[1] = inst.y + sy;
            out[2] = inst.z - sx * s + sz * c;
        }

        void InstanceTransformNormal(const MeshInstance& inst, float nx, float ny, float nz, float out[3])
        {
            const float c = std::cos(inst.yaw);
            const float s = std::sin(inst.yaw);
            float x = nx * c + nz * s;
            float y = ny;
            float z = -nx * s + nz * c;
            const float len = std::sqrt(x * x + y * y + z * z);
            if (len > 0.0f)
            {
                const float inv = 1.0f / len;
                x *= inv; y *= inv; z *= inv;
            }
            out[0] = x; out[1] = y; out[2] = z;
        }

        void UnpackTint(uint32_t rgba8, float out[4])
        {
            out[0] = static_cast<float>(rgba8 & 0xFFu) * (1.0f / 255.0f);
            out[1] = static_cast<float>((rgba8 >> 8) & 0xFFu) * (1.0f / 255.0f);
            out[2] = static_cast<float>((rgba8 >> 16) & 0xFFu) * (1.0f / 255.0f);
            out[3] = static_cast<float>((rgba8 >> 24) & 0xFFu) * (1.0f / 255.0f);
        }

        void MultiplyTint(const float vertexColour[4], uint32_t tint, float out[4])
        {
            float t[4];
            UnpackTint(tint, t);
            for (int i = 0; i < 4; ++i) { out[i] = vertexColour[i] * t[i]; }
        }
    } // namespace Bgfx3D
} // namespace Dia
