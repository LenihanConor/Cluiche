#pragma once

// DiaCellFieldBake registry adapter: gathers per-cell layers out of a DiaCellLayers registry into plain arrays
// (BakeInputs) that Bake()/BakeRegion() consume. Kept apart from CellFieldBake.h so the core bake API has no
// DiaCellLayers include.
//
// Threading (PD-002): CellLayerDesc::read is owner-PU only, so GatherFromRegistry must run on the registry's
// owning PU. It performs every read synchronously on the calling thread. The bake itself needs only the arrays.

#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCore/CRC/StringCRC.h>

#include <cstdint>

namespace Dia::CellLayers { class CellLayerRegistry; }

namespace Dia::CellFieldBake
{
    // Owns the arrays a gather fills. Sized by GatherFromRegistry (or Resize). Non-copyable, movable.
    // BakeInputs produced from it point into it, so it must outlive any bake that uses those inputs and a later
    // gather/Resize invalidates them.
    class InputScratch
    {
    public:
        InputScratch() = default;
        ~InputScratch() { Release(); }
        InputScratch(const InputScratch&) = delete;
        InputScratch& operator=(const InputScratch&) = delete;
        InputScratch(InputScratch&& other) noexcept;
        InputScratch& operator=(InputScratch&& other) noexcept;

        // Allocates storage for cellCount cells and scalarCount float layers. Contents are zeroed. False on
        // allocation overflow (cellCount * scalarCount) or zero cellCount; the scratch is then empty.
        bool Resize(uint32_t cellCount, uint32_t scalarCount);

        uint32_t      CellCount() const { return mCellCount; }
        uint32_t      ScalarCount() const { return mScalarCount; }
        uint8_t*      Primary() { return mPrimary; }
        uint8_t*      Secondary() { return mSecondary; }
        float*        Layer(uint32_t i) { return mStorage + static_cast<size_t>(i) * mCellCount; }
        const float* const* LayerTable() const { return mTable; }
        float*        Temp() { return mTemp; }   // cellCount floats; staging for class layers

    private:
        void Release();

        uint32_t      mCellCount = 0;
        uint32_t      mScalarCount = 0;
        uint8_t*      mPrimary = nullptr;
        uint8_t*      mSecondary = nullptr;
        float*        mStorage = nullptr;     // scalarCount * cellCount floats
        const float** mTable = nullptr;       // scalarCount pointers into mStorage
        float*        mTemp = nullptr;        // cellCount floats
    };

    struct RegistryLayerIds
    {
        Dia::Core::StringCRC        primaryClass;
        Dia::Core::StringCRC        secondaryClass;
        const Dia::Core::StringCRC* scalars = nullptr;   // scalarCount ids; may be null only when scalarCount is 0
        uint32_t                    scalarCount = 0;
    };

    enum class InputResult { Ok, MissingLayer, GridMismatch, TooManyClasses, NullArg };

    // Reads the named layers through CellLayerDesc::read into `scratch` and fills `out`.
    //  - MissingLayer: an id is not registered, or its desc has no read delegate or grid. *failedLayer = that id.
    //  - GridMismatch: a layer is registered on a different CellGridDesc than the primary layer. *failedLayer = it.
    //  - TooManyClasses: a class layer holds a value that is not an integer in [0, kMaxPrimary) (primary) or
    //    [0, kMaxSecondary) (secondary). Class layers are float-backed in DiaCellLayers (Float or Category kind
    //    both accepted); negative, fractional, NaN or over-cap values are all rejected this way. *failedLayer = it.
    //  - NullArg: scalars null with scalarCount > 0, or the grid is empty. failedLayer may be null (no report).
    // On Ok, `out` points into `scratch` and at the layers' CellGridDesc, which is borrowed from the registered
    // layer owner (not copied) and must outlive the bake. outsideScalars is left null for the caller to set.
    // On any non-Ok result `out` is reset to a default BakeInputs. Layer ids are never written on Ok.
    InputResult GatherFromRegistry(const Dia::CellLayers::CellLayerRegistry& registry, const RegistryLayerIds& ids,
                                   InputScratch& scratch, BakeInputs& out, Dia::Core::StringCRC* failedLayer);
}
