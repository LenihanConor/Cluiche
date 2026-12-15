// Hydrology debug command sink: the mutations the debug commands perform on the sim (parameter set, preset).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md ("Commands", AC 19 direct half, AC 20)
// Mirrors Weather's IWeatherCommandSink / DirectSink. state, basins, find and balance are queries, not mutations,
// and do not go through the sink. QueuedSink posts into the stage queue (applies at Capture).
#pragma once

#include <DiaAttribute/ParamBinding.h>
#include <DiaAttribute/ParameterFile.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String64.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>

#include <string>

namespace Draoi::HexWorld::Hydrology {
class HydrologySimulation;
}

namespace CoW {
namespace Hydrology {

class HydrologyStage;

// Result of applying a mutation through a sink. On failure `message` is the underlying error text.
struct SinkResult
{
    bool success = false;
    Dia::Core::Containers::String256 message;

    static SinkResult Ok(const char* msg = "applied")
    {
        SinkResult r;
        r.success = true;
        r.message.SetText(msg);
        return r;
    }

    static SinkResult Error(const char* msg)
    {
        SinkResult r;
        r.success = false;
        r.message.SetText(msg);
        return r;
    }
};

// Injected preset source. The presets feature (LoadHydrologyPreset / ApplyHydrologyPreset) is not built yet, so the
// sink talks to this interface and tests use a fake. A refused Apply must change nothing (AC 20).
class IHydrologyPresetLoader
{
public:
    virtual ~IHydrologyPresetLoader() = default;

    // Applies the named preset to the sim. false with `err` set (and nothing changed) for an unknown name or a failure.
    virtual bool Apply(const char* name, Draoi::HexWorld::Hydrology::HydrologySimulation& sim, std::string& err) = 0;

    // Appends every available preset name to `out` (the implementation reserves the capacity it needs).
    virtual void ListNames(Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& out) const = 0;
};

class IHydrologyCommandSink
{
public:
    virtual ~IHydrologyCommandSink() = default;

    // Sets one parameter (scalar key or `<key>.<mapKey>`). Strict and atomic.
    virtual SinkResult SetParameter(const char* key, const Json::Value& value) = 0;

    // Applies a named preset. Unknown name is an error and changes nothing.
    virtual SinkResult ApplyPreset(const char* name) = 0;

    // Appends the available preset names (empty when no loader is attached).
    virtual void ListPresetNames(Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& out) const = 0;
};

// Direct sink: applies mutations immediately over a HydrologySimulation& and its ParameterFile (headless runner,
// scenario setup). The parameter path is ParamSetAdapter: it calls ParameterFile::Set and adds no validation, so it
// accepts exactly what the file accepts and surfaces the file's own error text.
class DirectSink : public IHydrologyCommandSink
{
public:
    // `binding` must be resolved against file.Schema(). `loader` may be null (presets are then refused).
    DirectSink(Draoi::HexWorld::Hydrology::HydrologySimulation& sim, Dia::Attribute::ParameterFile& file,
               Dia::Attribute::ParamBinding<Draoi::HexWorld::Hydrology::HydrologyParameters>& binding,
               IHydrologyPresetLoader* loader = nullptr)
        : mSim(sim), mFile(file), mBinding(binding), mLoader(loader) {}

    SinkResult SetParameter(const char* key, const Json::Value& value) override;
    SinkResult ApplyPreset(const char* name) override;
    void ListPresetNames(Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& out) const override;

    // The current parameter values as the struct Step() takes; pass it to HydrologySimulation::Step so a Set is effective.
    Draoi::HexWorld::Hydrology::HydrologyParameters Snapshot() const;

private:
    Draoi::HexWorld::Hydrology::HydrologySimulation& mSim;
    Dia::Attribute::ParameterFile& mFile;
    Dia::Attribute::ParamBinding<Draoi::HexWorld::Hydrology::HydrologyParameters>& mBinding;
    IHydrologyPresetLoader* mLoader;
};

// Queued sink: posts into the stage's mutation queue (SimPU), applied in arrival order at the next Capture, so a Set is
// effective for the step that Capture latches. Parameter sets go through HydrologyStage::QueueParameterSet, which is
// stricter than the direct path in one way: init-only keys are refused (spec D1). A full queue gives an error reply and
// queues nothing. Presets: the stage has no queued preset apply, so ApplyPreset is refused with an error (nothing queued);
// use the direct sink between steps. `loader` is only used to list names.
class QueuedSink : public IHydrologyCommandSink
{
public:
    explicit QueuedSink(HydrologyStage& stage, IHydrologyPresetLoader* loader = nullptr) : mStage(stage), mLoader(loader) {}

    SinkResult SetParameter(const char* key, const Json::Value& value) override;
    SinkResult ApplyPreset(const char* name) override;
    void ListPresetNames(Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& out) const override;

private:
    HydrologyStage& mStage;
    IHydrologyPresetLoader* mLoader;
};

}  // namespace Hydrology
}  // namespace CoW
