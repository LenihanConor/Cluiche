////////////////////////////////////////////////////////////////////////////////
// Filename: BgfxTestShaders.h
//
// Test-only locator for the cooked bgfx shaders. The test process cwd does not
// contain them, so the root is found by walking up from the executable path
// (then the cwd) until <dir>/Cluiche/bin/CluicheTest/<Config>/x64/assets/shaders
// exists. Missing shaders must FAIL a test (build the game first), not skip it.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstdio>
#include <string>
#include <sys/stat.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace Dia
{
    namespace Bgfx
    {
        namespace Testing
        {
            namespace Detail
            {
                inline bool DirExists(const std::string& p)
                {
                    struct _stat st;
                    return _stat(p.c_str(), &st) == 0 && (st.st_mode & _S_IFDIR) != 0;
                }

                inline bool WalkUp(std::string dir, std::string& out)
                {
                    static const char* kConfigs[] = { "Debug", "Release" };
                    for (int guard = 0; guard < 16 && !dir.empty(); ++guard)
                    {
                        for (const char* cfg : kConfigs)
                        {
                            const std::string cand = dir + "/Cluiche/bin/CluicheTest/" + cfg + "/x64/assets/shaders";
                            if (DirExists(cand)) { out = cand; return true; }
                        }
                        const size_t cut = dir.find_last_of("/\\");
                        if (cut == std::string::npos) break;
                        dir.resize(cut);
                    }
                    return false;
                }

                inline const std::string& Resolved()
                {
                    static std::string root;
                    static bool done = false;
                    if (!done)
                    {
                        done = true;
                        char exe[MAX_PATH] = {};
                        GetModuleFileNameA(nullptr, exe, MAX_PATH);
                        if (!WalkUp(exe, root))
                        {
                            char cwd[MAX_PATH] = {};
                            GetCurrentDirectoryA(MAX_PATH, cwd);
                            WalkUp(cwd, root);
                        }
                    }
                    return root;
                }
            }

            // True when the cooked shader root was found.
            inline bool IsAvailable() { return !Detail::Resolved().empty(); }

            // Root to pass to ShaderProgram::LoadFromPath (backend subdir "dx11" under it).
            // Empty string when not found.
            inline const char* ShaderRoot() { return Detail::Resolved().c_str(); }

            // Human-readable explanation for a failing ASSERT when IsAvailable() is false.
            inline const char* MissingMessage()
            {
                return "Cooked shaders not found: expected <repo>/Cluiche/bin/CluicheTest/{Debug|Release}/x64/assets/shaders "
                       "above the test executable. `dia run googletest` cooks them (compile-code stage); re-run it without --no-build.";
            }
        } // namespace Testing
    } // namespace Bgfx
} // namespace Dia
