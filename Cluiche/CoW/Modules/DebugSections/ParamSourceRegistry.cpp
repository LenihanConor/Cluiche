#include "Modules/DebugSections/ParamSourceRegistry.h"

#ifdef DIA_DEBUG

#include <DiaAttribute/ParameterFile.h>

namespace CoW { namespace DebugSections {

bool ParamSourceRegistry::Add(const void* owner, Source source)
{
    if (!source)
    {
        return false;
    }
    for (Entry& e : mSources)
    {
        if (e.owner == owner)
        {
            e.source = std::move(source);
            return true;
        }
    }
    mSources.push_back(Entry{ owner, std::move(source) });
    return true;
}

bool ParamSourceRegistry::Add(const Dia::Attribute::ParameterFile* file)
{
    if (!file)
    {
        return false;
    }
    return Add(static_cast<const void*>(file), [file]() { return file; });
}

bool ParamSourceRegistry::Remove(const void* owner)
{
    for (auto it = mSources.begin(); it != mSources.end(); ++it)
    {
        if (it->owner == owner)
        {
            mSources.erase(it);
            return true;
        }
    }
    return false;
}

bool ParamSourceRegistry::Has(Dia::Core::StringCRC key) const
{
    for (const Entry& e : mSources)
    {
        const Dia::Attribute::ParameterFile* file = e.source();
        if (file && file->IsLoaded() && file->Schema().FindAttribute(key) != nullptr)
        {
            return true;
        }
    }
    return false;
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
