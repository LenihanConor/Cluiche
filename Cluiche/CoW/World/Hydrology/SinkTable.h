#pragma once

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldHydrology/WaterInput.h>

#include <stdint.h>

namespace CoW {
namespace Hydrology {

constexpr const char* kLogChannel = "HYD";

// Per-cell buffers a sink provider writes into. Pre-filled neutral (etMultiplier 1.0, draw 0.0).
// Providers multiply into etMultiplier and add into draw; they must never keep the pointers.
struct WaterSinkBuffers
{
    float* etMultiplier = nullptr;
    float* draw = nullptr;
    uint32_t cellCount = 0;
};

class IWaterSinkProvider
{
public:
    virtual ~IWaterSinkProvider() = default;
    virtual void AddSinks(uint64_t stepDay, const WaterSinkBuffers& buffers) = 0;
};

// Registry of up to kMaxProviders sink providers, kept sorted by ascending StringCRC value so the
// float result is bit-identical whatever the registration order. Fill runs at Capture on SimPU.
class SinkTable
{
public:
    static constexpr uint32_t kMaxProviders = 8;

    // False for a null provider, a duplicate id, or when kMaxProviders are already registered.
    bool Register(Dia::Core::StringCRC id, IWaterSinkProvider* provider);
    // Immediate. Returns false if the id was not registered.
    bool Unregister(Dia::Core::StringCRC id);
    uint32_t ProviderCount() const { return mCount; }

    // With no provider registered the arrays are released and Inputs() is neutral (null arrays).
    // Otherwise sizes the arrays to cellCount, fills them neutral, and calls each provider in ascending id order.
    // Output validation is per provider: bad cells (non-finite or negative) are restored to the value before
    // that provider ran (i.e. that provider contributes neutral to that cell), one Error is logged per provider
    // id (for the life of its registration), and the bad-output flag is set. Other providers and cells are unaffected.
    void Fill(uint64_t stepDay, uint32_t cellCount);

    // Points into the table's arrays; valid until the next Fill.
    Draoi::HexWorld::Hydrology::WaterSinkInputs Inputs() const;

    bool BadProviderOutput() const { return mBadOutput; }
    void ClearBadProviderOutput() { mBadOutput = false; }

private:
    struct Entry
    {
        Dia::Core::StringCRC id;
        IWaterSinkProvider* provider = nullptr;
        bool errorLogged = false;
    };

    Entry mEntries[kMaxProviders];
    uint32_t mCount = 0;
    bool mBadOutput = false;
    Dia::Core::Containers::DynamicArray<float> mEtMultiplier;
    Dia::Core::Containers::DynamicArray<float> mDraw;
    Dia::Core::Containers::DynamicArray<float> mScratchEt;
    Dia::Core::Containers::DynamicArray<float> mScratchDraw;
};

} // namespace Hydrology
} // namespace CoW
