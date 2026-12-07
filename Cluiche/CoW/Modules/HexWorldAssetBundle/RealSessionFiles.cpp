#include "RealSessionFiles.h"

#include <DraoiHexWorldSimRunner/AtomicWrite.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace CoW {

bool RealSessionFiles::Read(const std::string& path, std::string& text)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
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
    return Draoi::HexWorld::SimRunner::AtomicWrite(path.c_str(), text.data(), text.size(), err);
}

bool RealSessionFiles::Remove(const std::string& path)
{
    std::error_code ec;
    return std::filesystem::remove(path, ec);
}

} // namespace CoW
