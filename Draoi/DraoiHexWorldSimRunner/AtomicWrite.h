// Atomic file write: temp file beside the target, then rename over it.
#pragma once

#include <DiaCore/Strings/String256.h>

#include <cstddef>

namespace Draoi::HexWorld::SimRunner
{
    struct AtomicWriteError
    {
        Dia::Core::Containers::String256 message;
    };

    // Test-only failure injection. Called before each chunk is written with the bytes written so far;
    // returning true aborts the write as if the disk failed. Production callers pass nullptr.
    struct AtomicWriteHooks
    {
        bool (*failAfterBytes)(size_t bytesWritten) = nullptr;
    };

    // Writes size bytes to path via <path>.tmp then rename. Creates no directories. On failure the original
    // file is untouched, no temp file remains, and err.message describes the problem (naming the path).
    bool AtomicWrite(const char* path, const char* bytes, size_t size, AtomicWriteError& err, const AtomicWriteHooks* hooks = nullptr);
}
