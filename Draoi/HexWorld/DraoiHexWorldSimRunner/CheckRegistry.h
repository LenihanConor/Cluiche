// CheckRegistry: the full set of checks a game registers. Non-owning; supplies the name lookup the baseline needs.
#pragma once

#include <DraoiHexWorldSimRunner/BaselineStore.h>
#include <DraoiHexWorldSimRunner/CheckTypes.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String128.h>

namespace Draoi::HexWorld::SimRunner
{
    class CheckRegistry
    {
    public:
        // The check must outlive the registry. False for a duplicate id (the first registration stays).
        bool Add(const ICheck& check);

        unsigned int Count() const { return mChecks.Size(); }
        const ICheck& At(unsigned int index) const { return *mChecks[index]; }    // registration order
        const ICheck* Find(Dia::Core::StringCRC id) const;
        // The check's name is its StringCRC text.
        bool NameOf(Dia::Core::StringCRC id, Dia::Core::Containers::String128& out) const;
        // A lookup bound to this registry (valid while the registry is alive and unmoved).
        NameLookup AsNameLookup() const;

    private:
        Dia::Core::Containers::DynamicArray<const ICheck*> mChecks;
    };
}
