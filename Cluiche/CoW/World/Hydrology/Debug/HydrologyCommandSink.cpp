#include <World/Hydrology/Debug/HydrologyCommandSink.h>

#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <World/Hydrology/HydrologyStage.h>

#include <cstdio>

namespace CoW {
namespace Hydrology {

SinkResult DirectSink::SetParameter(const char* key, const Json::Value& value)
{
    if (key == nullptr || key[0] == '\0')
    {
        return SinkResult::Error("key: missing");
    }
    // ParamSetAdapter: straight to ParameterFile::Set, no validation of our own.
    Dia::Attribute::ParamError err;
    if (!mFile.Set(Dia::Core::StringCRC(key), value, err))
    {
        char text[256];
        std::snprintf(text, sizeof(text), "%s: %s", key, err.reason.AsCStr());
        return SinkResult::Error(text);
    }
    return SinkResult::Ok();
}

SinkResult DirectSink::ApplyPreset(const char* name)
{
    if (mLoader == nullptr)
    {
        return SinkResult::Error("preset: no preset loader available");
    }
    if (name == nullptr || name[0] == '\0')
    {
        return SinkResult::Error("name: missing");
    }
    std::string err;
    if (!mLoader->Apply(name, mSim, err))
    {
        return SinkResult::Error(err.empty() ? "preset: apply failed" : err.c_str());
    }
    return SinkResult::Ok();
}

void DirectSink::ListPresetNames(Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& out) const
{
    if (mLoader != nullptr)
    {
        mLoader->ListNames(out);
    }
}

Draoi::HexWorld::Hydrology::HydrologyParameters DirectSink::Snapshot() const
{
    Draoi::HexWorld::Hydrology::HydrologyParameters p;
    mBinding.Snapshot(mFile.Values(), p);
    return p;
}

SinkResult QueuedSink::SetParameter(const char* key, const Json::Value& value)
{
    if (key == nullptr || key[0] == '\0')
    {
        return SinkResult::Error("key: missing");
    }
    if (!value.isNumeric())
    {
        char text[256];
        std::snprintf(text, sizeof(text), "%s: value must be a number", key);
        return SinkResult::Error(text);
    }
    ParamError err;
    if (!mStage.QueueParameterSet(key, static_cast<float>(value.asDouble()), err))
    {
        char text[512];
        std::snprintf(text, sizeof(text), "%s: %s", key, err.reason);
        return SinkResult::Error(text);
    }
    return SinkResult::Ok("queued: takes effect at the next Capture");
}

SinkResult QueuedSink::ApplyPreset(const char*)
{
    // HydrologyStage has no queued preset apply (the loader mutates a HydrologySimulation directly); nothing is queued.
    return SinkResult::Error("preset: not available through the queued sink, apply it with the direct sink between steps");
}

void QueuedSink::ListPresetNames(Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& out) const
{
    if (mLoader != nullptr)
    {
        mLoader->ListNames(out);
    }
}

}  // namespace Hydrology
}  // namespace CoW
