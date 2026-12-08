#include <DraoiHexWorldSimRunner/CheckRegistry.h>

namespace Draoi::HexWorld::SimRunner
{
    namespace
    {
        bool NameOfThunk(void* context, Dia::Core::StringCRC id, Dia::Core::Containers::String128& out)
        {
            return static_cast<const CheckRegistry*>(context)->NameOf(id, out);
        }
    }

    bool CheckRegistry::Add(const ICheck& check)
    {
        if (Find(check.Id()) != nullptr)
        {
            return false;
        }
        if (mChecks.Size() == mChecks.Capacity())
        {
            mChecks.Reserve(mChecks.Capacity() < 8 ? 8 : mChecks.Capacity() * 2);
        }
        mChecks.Add(&check);
        return true;
    }

    const ICheck* CheckRegistry::Find(Dia::Core::StringCRC id) const
    {
        for (unsigned int i = 0; i < mChecks.Size(); ++i)
        {
            if (mChecks[i]->Id() == id)
            {
                return mChecks[i];
            }
        }
        return nullptr;
    }

    bool CheckRegistry::NameOf(Dia::Core::StringCRC id, Dia::Core::Containers::String128& out) const
    {
        const ICheck* check = Find(id);
        if (check == nullptr)
        {
            return false;
        }
        out.SetText(check->Id().AsChar());
        return true;
    }

    NameLookup CheckRegistry::AsNameLookup() const
    {
        NameLookup lookup;
        lookup.nameOf = &NameOfThunk;
        lookup.context = const_cast<CheckRegistry*>(this);
        return lookup;
    }
}
