// BaselineStore: frozen magnitudes for Default checks, per world. Load / Lookup / Compare / Record / Serialize.
#pragma once

#include <DraoiHexWorldSimRunner/CheckTypes.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String128.h>
#include <DiaCore/Strings/String256.h>

#include <DiaCore/Json/external/json/json.h>

namespace Draoi::HexWorld::SimRunner
{
    struct BaselineError
    {
        Dia::Core::Containers::String256 message;
    };

    // Resolves a check id to its name; the registry supplies it. Return false when the id is unknown.
    struct NameLookup
    {
        bool (*nameOf)(void* context, Dia::Core::StringCRC id, Dia::Core::Containers::String128& out) = nullptr;
        void* context = nullptr;
    };

    class BaselineStore
    {
    public:
        static constexpr const char* kFormat = "draoi.simrunner_baseline";
        static constexpr int         kVersion = 1;

        struct CompareResult
        {
            CheckState state = CheckState::Pending;
            bool       recorded = false;   // true when a baseline entry existed
        };

        // Atomic: on failure the store is unchanged and err.message says why.
        bool Load(const Json::Value& root, BaselineError& err);

        bool Lookup(Dia::Core::StringCRC world, Dia::Core::StringCRC check, double& out) const;

        // Hard results are returned with their own state and recorded == false.
        CompareResult Compare(const CheckResult& defaultCheck, Dia::Core::StringCRC world) const;

        // Records Default results that are Pass or MagnitudeMiss with a finite measured value.
        // force == false adds only absent entries; force == true replaces all of this world's entries.
        // Atomic: an id with no known name fails (naming the id in hex) and records nothing.
        bool Record(Dia::Core::StringCRC world, const char* worldName, const Dia::Core::Containers::DynamicArray<CheckResult>& results,
                    const NameLookup& names, bool force, BaselineError& err);

        // Keys sorted by name; the Json::Value holds exact doubles (write with 17 significant digits).
        bool Serialize(Json::Value& out) const;

        unsigned int EntryCount() const { return mEntries.Size(); }

    private:
        struct Entry
        {
            Dia::Core::StringCRC             world;
            Dia::Core::StringCRC             check;
            Dia::Core::Containers::String128 worldName;
            Dia::Core::Containers::String128 checkName;
            double                           value = 0.0;
            bool                             thresholdsOnly = false;
        };

        int  Find(Dia::Core::StringCRC world, Dia::Core::StringCRC check) const;
        static void ReplaceAll(Dia::Core::Containers::DynamicArray<Entry>& dst, const Dia::Core::Containers::DynamicArray<Entry>& src);   // DynamicArray::Swap is unsafe
        static void AddEntry(Dia::Core::Containers::DynamicArray<Entry>& list, const Entry& e);

        Dia::Core::Containers::DynamicArray<Entry> mEntries;
    };
}
