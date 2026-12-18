#pragma once

// DiaToonShading: stylised toon shading techniques as bgfx shader includes plus parameter structs.
// Shader includes live under Shaders/toon/ and are used as #include <toon/...>. Offline cook only.
namespace Dia::ToonShading
{
    // Bumped when the shader include set or parameter layout changes incompatibly.
    constexpr int kToonShadingVersion = 1;
}
