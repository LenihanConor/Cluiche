// IWorldSimAdapter: the per-sim seam the runner drives. Plus the opaque data bags (SimParams, SetupList) a plan carries.
#pragma once

#include <DraoiHexWorldSimRunner/BakedWorld.h>
#include <DraoiHexWorldSimRunner/RecordingTrace.h>

#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String64.h>

#include <cstdint>
#include <memory>

namespace Draoi::HexWorld::SimRunner
{
    enum class ExecutorKind : uint8_t { Capped, ReverseOrder7 };

    // One tagged value: key to a number or a string. Opaque to the kit; the adapter validates it.
    struct SimParam
    {
        Dia::Core::StringCRC            key;
        bool                            isText = false;
        double                          number = 0.0;
        Dia::Core::Containers::String64 text;
    };

    constexpr unsigned int kMaxSimParams = 8;
    constexpr unsigned int kMaxSetupArgs = 4;
    constexpr unsigned int kMaxSetupCommands = 8;

    using SimParams = Dia::Core::Containers::DynamicArrayC<SimParam, kMaxSimParams>;

    // Applied by the adapter between weeks: before stepping published week `week` (1-based).
    struct SetupCommand
    {
        uint32_t                                                       week = 1;
        Dia::Core::StringCRC                                           name;
        Dia::Core::Containers::DynamicArrayC<SimParam, kMaxSetupArgs>  args;
    };
    using SetupList = Dia::Core::Containers::DynamicArrayC<SetupCommand, kMaxSetupCommands>;

    struct RunConfig
    {
        uint32_t     weeks = 0;          // published weeks the runner will step
        uint32_t     spinUpWeeks = 0;    // performed by the adapter inside Start, not recorded
        ExecutorKind executor = ExecutorKind::Capped;
    };

    struct StepProfile
    {
        double   cpuMs = 0.0;
        uint32_t rangeCount = 0;
    };

    struct AdapterError
    {
        Dia::Core::Containers::String256 message;
    };

    // One instance runs one run at a time; the runner calls Start per run.
    class IWorldSimAdapter
    {
    public:
        virtual ~IWorldSimAdapter() = default;
        virtual Dia::Core::StringCRC SimKind() const = 0;   // identifies the sim so checks can downcast the trace
        // Begins one run and performs spin-up. A bad parameter or setup value returns false with the reason.
        virtual bool Start(const BakedWorld& world, const SimParams& params, const SetupList& setup, const RunConfig& config, AdapterError& err) = 0;
        virtual bool StepWeek(AdapterError& err) = 0;                       // advances one published week
        virtual void CommittedLayers(RecordingTrace& trace) = 0;            // appends the just-committed layers
        virtual StepProfile GetLastProfile() const = 0;
        // Optional: read-only sim data for the run just started, handed to the run's trace (RecordingTrace::SetRunData). A
        // snapshot: later runs of this adapter must not change it. Called by the runner after a successful Start. Default: none.
        virtual std::shared_ptr<const void> RunData() const { return nullptr; }
    };
}
