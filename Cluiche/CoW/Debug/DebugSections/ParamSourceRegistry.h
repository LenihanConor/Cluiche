#pragma once

#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>

#include <cstddef>
#include <functional>
#include <vector>

namespace Dia { namespace Attribute { class ParameterFile; } }

namespace CoW { namespace DebugSections {

// The set of bound ParameterFiles the shared debug sections can resolve `kParam` tool refs against. A source is an
// accessor, not a pointer, because a system may replace its file on a (re)load: the accessor is called at every query
// and may return null (nothing loaded = contributes nothing). A key resolves when any registered, loaded file's schema
// has an attribute of that name. Sim thread only (not thread-safe).
class ParamSourceRegistry
{
public:
    using Source = std::function<const Dia::Attribute::ParameterFile*()>;

    // Registers `source` under `owner` (an identity token, usually the owning object). A second Add with the same owner
    // replaces the first. A null source is ignored. Returns true when a new entry was added or replaced.
    bool Add(const void* owner, Source source);
    // Fixed-file convenience: `file` must outlive its registration. Owner token is the file pointer. Null is ignored.
    bool Add(const Dia::Attribute::ParameterFile* file);
    // Removes the entry for `owner`. False if there was none.
    bool Remove(const void* owner);
    bool Remove(const Dia::Attribute::ParameterFile* file) { return Remove(static_cast<const void*>(file)); }

    bool Has(Dia::Core::StringCRC key) const;
    size_t Count() const { return mSources.size(); }

private:
    struct Entry
    {
        const void* owner;
        Source source;
    };
    std::vector<Entry> mSources;
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
