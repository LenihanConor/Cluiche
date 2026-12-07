#pragma once
#include <Modules/HexWorldAssetBundle/SessionHint.h>

namespace CoW {

// Real file system adapter: Write goes through AtomicWrite after creating the folder.
class RealSessionFiles : public ISessionFiles
{
public:
    bool Read(const std::string& path, std::string& text) override;
    bool Write(const std::string& path, const std::string& text) override;
    bool Remove(const std::string& path) override;
};

} // namespace CoW
