#pragma once

#include <string>

namespace CoW {

// Minimal text edit of `config.default_world` in cow.diagame. Every other byte of `text` is preserved
// (line endings, unsorted keys, indentation). Returns false with `error` set and `outText` untouched
// when the file is not safe to edit or the edit would change anything but `config.default_world`.
class DiagameEditor
{
public:
    static bool SetDefaultWorld(const std::string& text, const std::string& bundleId,
                                std::string& outText, std::string& error);
};

} // namespace CoW
