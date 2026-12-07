#pragma once
#include <DiaGraphics3D/Camera3D.h>
#include <DiaMaths/Core/Angle.h>
#include <DiaMaths/Vector/Vector3D.h>
#include <cstdint>

namespace CluicheTest {

// RenderPU -> SimPU result of the RenderTarget3D GPU sequence. Plain data: one FrameStream value.
struct RenderTarget3DResult
{
    uint32_t phase       = 0;      // RenderTarget3DRenderModule::Phase reached
    bool     finished    = false;  // the whole sequence ran to the end
    bool     failed      = false;  // a render-side check failed (see log channel CluicheTest)
    // Individual render-side checks (valid once finished).
    bool     redirectOk  = false;  // AC3: target holds mesh colour at the mesh probe and clear colour at the clear probe
    bool     noPresentOk = false;  // AC3: with present off the target still holds the mesh
    bool     resizeOk    = false;  // AC10: target Width/Height tracked every resize
    bool     bytesOk     = false;  // AC10: ByteSize stable for a repeated size and after returning to the start size
    bool     afterOk     = false;  // AC8/AC10: target read directly after the resizes still holds the mesh
    bool     passOk      = false;  // Feature F: post pass load / SetPassParams / SetPassEnabled calls succeeded
    uint32_t resizes     = 0;
    // Render -> sim request: draw the scene with the alternate look (very bright ambient, no light) while
    // the present is off, so a leak of the current scene onto the backbuffer is distinguishable from the
    // stale pixels the backbuffer keeps when nothing clears or draws it.
    bool     altLook     = false;
    // Render -> sim request: the heightfield scene (Feature E) is running. The sim sends the heightfield
    // camera (MakeHeightfieldSceneCamera) and no meshes, because the heightfield is drawn by the render
    // half into the opaque view, which Canvas3D gives the frame's camera.
    bool     heightfieldScene = false;
};

// Heightfield scene (Feature E task 2), shared by the sim half (camera) and the render half (mesh,
// height texture, probes). World is y-down, negative z up. The field is 24 x 18 world units at one vertex
// per unit and 2 height texels per unit; with 9-vertex chunks that is 3 x 3 chunks, the bottom row partial.
constexpr float    kHfExtentX = 24.0f;
constexpr float    kHfExtentY = 18.0f;
constexpr uint32_t kHfChunkVerts = 9;
constexpr float    kHfVertsPerUnit = 1.0f;
constexpr float    kHfTexelsPerUnit = 2.0f;
constexpr float    kHfHeightScale = 1.0f;

// Tilted view from the south looking at the field centre (up = -z).
inline Dia::Graphics3D::Camera3D MakeHeightfieldSceneCamera(float aspect)
{
    Dia::Graphics3D::Camera3D camera;
    camera.SetView(Dia::Maths::Vector3D(kHfExtentX * 0.5f, kHfExtentY * 0.5f + 14.0f, -22.0f),
                   Dia::Maths::Vector3D(kHfExtentX * 0.5f, kHfExtentY * 0.5f, 0.0f),
                   Dia::Maths::Vector3D(0.0f, 0.0f, -1.0f));
    camera.SetPerspective(Dia::Maths::Angle::FromDegrees(60.0f), aspect, 0.1f, 1000.0f);
    return camera;
}

} // namespace CluicheTest
