#include <DraoiHexWorldSimRunner/AtomicWrite.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

namespace Draoi::HexWorld::SimRunner
{
    namespace
    {
        constexpr size_t kChunk = 4096;

        bool Fail(AtomicWriteError& err, const char* what, const std::string& path)
        {
            err.message = Dia::Core::Containers::String256("%s: %s", what, path.c_str());
            return false;
        }

        void RemoveQuiet(const std::string& p)
        {
            std::error_code ec;
            std::filesystem::remove(p, ec);
        }
    }

    bool AtomicWrite(const char* path, const char* bytes, size_t size, AtomicWriteError& err, const AtomicWriteHooks* hooks)
    {
        const std::string target = path ? path : "";
        const std::string tmp = target + ".tmp";

        FILE* f = nullptr;
        if (target.empty() || fopen_s(&f, tmp.c_str(), "wb") != 0 || !f)
        {
            return Fail(err, "AtomicWrite cannot open temp file for", target);
        }

        size_t written = 0;
        bool ok = true;
        while (written < size)
        {
            if (hooks && hooks->failAfterBytes && hooks->failAfterBytes(written))
            {
                ok = false;
                break;
            }
            const size_t n = (size - written < kChunk) ? size - written : kChunk;
            if (fwrite(bytes + written, 1, n, f) != n)
            {
                ok = false;
                break;
            }
            written += n;
        }
        if (ok && size == 0 && hooks && hooks->failAfterBytes && hooks->failAfterBytes(0))
        {
            ok = false;
        }
        if (ok && fflush(f) != 0)
        {
            ok = false;
        }
        if (fclose(f) != 0)
        {
            ok = false;
        }
        if (!ok)
        {
            RemoveQuiet(tmp);
            return Fail(err, "AtomicWrite failed writing", target);
        }

        std::error_code ec;
        std::filesystem::rename(tmp, target, ec);
        if (ec)
        {
            RemoveQuiet(tmp);
            return Fail(err, "AtomicWrite cannot replace", target);
        }
        return true;
    }
}
