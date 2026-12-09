// SimRunner trace interface: read-only per-week, per-cell layer values produced by a hex-world sim run.
#pragma once

#include <DiaCore/CRC/StringCRC.h>

#include <cstdint>

namespace Draoi::HexWorld::SimRunner
{
    using LayerId = Dia::Core::StringCRC;

    // Minimal terrain read. Further reads are added additively by later check tasks.
    class IWorldView
    {
    public:
        virtual ~IWorldView() = default;
        virtual uint32_t CellCount() const = 0;
        // Sim-specific terrain handle for adapters and checks (no RTTI): returns the sim's own terrain object when this view
        // was built for `simKind`, else null. Default: none. The caller casts the pointer to the type the sim kind documents.
        virtual const void* SimData(Dia::Core::StringCRC simKind) const { (void)simKind; return nullptr; }
    };

    // Region of every cell. A trace without regions reports a single region.
    class IRegionMap
    {
    public:
        virtual ~IRegionMap() = default;
        virtual uint32_t RegionCount() const = 0;                  // always >= 1
        virtual uint32_t RegionOf(uint32_t cell) const = 0;        // < RegionCount()
    };

    // Weeks are 1-based: week 1 = first published week.
    class IWorldSimTrace
    {
    public:
        virtual ~IWorldSimTrace() = default;
        virtual Dia::Core::StringCRC SimKind() const = 0;          // identifies the sim (e.g. weather) for downcasting
        virtual uint32_t     WeekCount() const = 0;
        virtual bool         Has(LayerId layer, uint32_t week) const = 0;
        virtual float        Cell(LayerId layer, uint32_t week, uint32_t cell) const = 0;
        virtual const char*  LayerName(LayerId layer) const = 0;   // for messages; never null
        virtual const IWorldView& World() const = 0;
        virtual const IRegionMap& Regions() const = 0;
        // Optional sim-specific read-only run data (no RTTI): the adapter supplies it when the runner builds the trace (for
        // weather: terrain, run parameters, setup info). Returns the sim's own data object when this trace was built for
        // `simKind` and the adapter supplied data, else null. Checks must handle null. The data lives as long as the trace.
        virtual const void* RunData(Dia::Core::StringCRC simKind) const { (void)simKind; return nullptr; }
    };
}
