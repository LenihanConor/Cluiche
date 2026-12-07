#include "RealBundleFileSource.h"

#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace CoW {

bool RealBundleFileSource::Read(const std::string& path, std::string& text)
{
    std::ifstream in((std::filesystem::path(mRoot) / path).string(), std::ios::binary);
    if (!in)
    {
        DIA_LOG_WARNING("WAS", "WAS: cannot read bundle file '%s'", path.c_str());
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    text = ss.str();
    return true;
}

std::vector<std::string> RealBundleFileSource::List(const std::string& folder)
{
    std::vector<std::string> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(std::filesystem::path(mRoot) / folder, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file(ec)) continue;
        out.push_back(folder + "/" + it->path().filename().string());
    }
    if (ec)
    {
        DIA_LOG_WARNING("WAS", "WAS: error listing bundle folder '%s': %s", folder.c_str(), ec.message().c_str());
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace CoW
