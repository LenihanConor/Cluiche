#pragma once

#include <cstddef>
#include <cstdint>

namespace Dia::Graphics { struct CellGridDesc; }

// DiaCellFieldBake: data-only library that turns per-cell layers on a hex grid into continuous per-texel fields.
// Smooth scalar fields, majority class, owner cell, margin field, queries. No GPU code.
namespace Dia::CellFieldBake
{
    // Sentinel for no owner cell
    static constexpr uint16_t kNoOwner = 0xFFFF;

    // Maximum number of primary class values
    static constexpr uint32_t kMaxPrimary = 4;

    // Maximum number of secondary class values
    static constexpr uint32_t kMaxSecondary = 32;

    // Maximum number of texels in a baked field
    static constexpr uint32_t kMaxTexels = 1u << 24;

    // Gauges set on every successful Bake/BakeRegion (log channel "CFB").
    static constexpr const char* kMetricBakeMs = "cfb.bake_ms";        // last bake duration, milliseconds
    static constexpr const char* kMetricBakeBytes = "cfb.bake_bytes";  // last bake output size, bytes

    // Gauges for BakeWorld and incremental rebake (AC 11).
    static constexpr const char* kMetricTilesBaked = "cfb.tiles_baked";       // tiles baked by last BakeWorld/RebakeBegin/RebakeAll
    static constexpr const char* kMetricResidentBytes = "cfb.resident_bytes"; // live ByteSize + pending tiles ByteSize
    static constexpr const char* kMetricTileBakeMs = "cfb.tile_bake_ms";      // duration of last single tile bake (last-writer-wins)
    static constexpr const char* kMetricRebakeMs = "cfb.rebake_ms";           // wall-clock ms of last RebakeBegin
    static constexpr const char* kMetricPendingTiles = "cfb.pending_tiles";   // pending tile count

    // Bake parameters
    struct BakeParams
    {
        float    texelsPerUnit = 14.0f;
        float    sigma2 = 0.7f;
        float    warpAmplitude = 0.5f;
        uint8_t  primaryMajorityClass = 0;
        uint8_t  outsidePrimary = 1;
        uint32_t seed = 0;                 // offsets the warp noise
    };

    // Plain per-cell arrays, each width*height entries; borrowed, not owned.
    struct BakeInputs
    {
        const Dia::Graphics::CellGridDesc* grid = nullptr;
        const uint8_t*  primaryClass = nullptr;       // 0..kMaxPrimary-1
        const uint8_t*  secondaryClass = nullptr;     // 0..kMaxSecondary-1
        const float* const* scalarLayers = nullptr;   // scalarCount arrays
        const float*    outsideScalars = nullptr;     // scalarCount values, or null for 0
        uint32_t        scalarCount = 0;
    };

    // The warped sample point the bake uses for texel-space point (x, y), cell units. Exposed so extensions
    // sample at exactly the point the class decision used.
    void WarpedPoint(const BakeParams& params, float x, float y, float& wx, float& wy);

    class ITexelOwner;

    // A rectangle of texels in the global texel grid. A full bake is {0, 0, TW, TH}.
    struct TexelRect { uint32_t x = 0, y = 0, w = 0, h = 0; };

    // TW x TH for a given owner + params
    struct TexelGrid { uint32_t width = 0, height = 0; };

    // TW = ceil(extentX * T), TH = ceil(extentY * T). False on non-positive extents/T or overflow.
    bool ComputeTexelGrid(const ITexelOwner& owner, const BakeParams& params, TexelGrid& out);

    // Packed output for one rectangle, row-major w x h. Owns its memory.
    struct BakedFields
    {
        TexelRect rect;                         // which global texels these are
        uint32_t  scalarCount = 0;
        uint16_t* scalars = nullptr;            // IEEE half, scalarCount per texel, interleaved
        uint8_t*  primaryFraction = nullptr;    // kMaxPrimary per texel, 0..255 = 0..1
        uint8_t*  primary = nullptr;
        uint8_t*  secondary = nullptr;
        uint8_t*  margin = nullptr;
        uint16_t* owner = nullptr;

        BakedFields() = default;
        ~BakedFields() { Free(); }
        BakedFields(const BakedFields&) = delete;
        BakedFields& operator=(const BakedFields&) = delete;
        BakedFields(BakedFields&& other) noexcept;
        BakedFields& operator=(BakedFields&& other) noexcept;

        uint64_t Hash() const;                  // FNV-1a 64 over rect, then every array in a fixed order
        size_t   ByteSize() const;
        void     Free();                        // frees arrays and resets to empty
    };

    float    HalfToFloat(uint16_t h);
    uint16_t FloatToHalf(float f);

    // Allocates the packed arrays for `rect` (replacing any prior contents). False on empty rect or allocation failure.
    bool AllocateFields(TexelRect rect, uint32_t scalarCount, BakedFields& out);

    // Bakes exactly `rect` of the global texel grid into `out` (allocated by the call).
    bool BakeRegion(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, TexelRect rect, BakedFields& out);

    // Whole world: ComputeTexelGrid, then BakeRegion over the full rect.
    bool Bake(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, BakedFields& out);

    // CPU queries matching the drawn result. Coordinates in cell units; false outside the baked rect.
    bool OwnerAt(const BakedFields& fields, const BakeParams& params, float x, float y, uint16_t& out);
    bool SampleAt(const BakedFields& fields, const BakeParams& params, uint32_t scalarIndex, float x, float y, float& out);
}
