#include "RealSessionFiles.h"

#include <DraoiHexWorldSimRunner/AtomicWrite.h>
#include <DiaObservation/Log/DiaLog.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace CoW {

bool RealSessionFiles::Read(const std::string& path, std::string& text)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        DIA_LOG_DEBUG("WAS", "WAS: session hint file not found: '%s'", path.c_str());
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    text = ss.str();
    return true;
}

bool RealSessionFiles::Write(const std::string& path, const std::string& text)
{
    std::error_code ec;
    const std::filesystem::path parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    Draoi::HexWorld::SimRunner::AtomicWriteError err;
    const bool ok = Draoi::HexWorld::SimRunner::AtomicWrite(path.c_str(), text.data(), text.size(), err);
    if (!ok)
    {
        DIA_LOG_WARNING("WAS", "WAS: atomic write failed for session hint '%s'", path.c_str());
    }
    return ok;
}

bool RealSessionFiles::Remove(const std::string& path)
{
    std::error_code ec;
    const bool removed = std::filesystem::remove(path, ec);
    if (!removed || ec)
    {
        DIA_LOG_WARNING("WAS", "WAS: failed to remove session hint '%s': %s", path.c_str(), ec.message().c_str());
    }
    return removed && !ec;
}

} // namespace CoW
