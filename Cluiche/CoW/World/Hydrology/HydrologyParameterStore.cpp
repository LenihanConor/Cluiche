#include <World/Hydrology/HydrologyParameterStore.h>

#include <World/Hydrology/HydrologyParameterRules.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DraoiHexWorld/BiomeRegistry.h>

#include <cstring>

namespace CoW {
namespace Hydrology {

using Dia::Attribute::ParamWarnings;
using Draoi::HexWorld::Hydrology::HydrologyParameters;

namespace {
constexpr const char* kBiomeKeyRef = "draoi.biomes/biomes[].id";
constexpr const char* kSidecarName = "hydro_parameters";
constexpr const char* kChannel = "HYD";

void LogWarnings(const ParamWarnings& warn)
{
    for (uint32_t i = 0; i < warn.items.Size(); ++i)
    {
        DIA_LOG_WARNING(kChannel, "HYD: parameter pack warning at '%s': %s", warn.items[i].key.AsCStr(),
                        warn.items[i].reason.AsCStr());
    }
}
}

void HydrologyParameterStore::RegistryKeys::Build(const Draoi::HexWorld::BiomeRegistry& registry)
{
    mIds.clear();
    mNames.clear();
    mNamePtrs.clear();
    for (uint32_t i = 0; i < registry.Count(); ++i)
    {
        mIds.push_back(registry.Id(static_cast<Draoi::HexWorld::BiomeIndex>(i)));
        mNames.push_back(registry.IdText(static_cast<Draoi::HexWorld::BiomeIndex>(i)));
    }
    for (const std::string& n : mNames) { mNamePtrs.push_back(n.c_str()); }
}

bool HydrologyParameterStore::RegistryKeys::GetKeys(const char* keyRef, Dia::Attribute::MapKeys& out) const
{
    if (keyRef == nullptr || std::strcmp(keyRef, kBiomeKeyRef) != 0) { return false; }
    out.ids = mIds.data();
    out.names = mNamePtrs.data();
    out.count = static_cast<uint32_t>(mIds.size());
    return true;
}

HydrologyParameterStore::HydrologyParameterStore() {}
HydrologyParameterStore::~HydrologyParameterStore() {}

void HydrologyParameterStore::Copy(const Dia::Attribute::ParamError& from, ParamError& to)
{
    ParamError::Copy(to.key, sizeof(to.key), from.key.AsCStr());
    ParamError::Copy(to.reason, sizeof(to.reason), from.reason.AsCStr());
    if (to.key[0] == '\0') { ParamError::Copy(to.key, sizeof(to.key), "sidecar"); }
}

bool HydrologyParameterStore::Bind(Dia::Attribute::ParamBinding<HydrologyParameters>& binding,
                                   const Dia::Attribute::ParameterFile& file, ParamError& err) const
{
    Draoi::HexWorld::Hydrology::BindHydrologyParameters(binding, mRegistry->Count());
    Dia::Attribute::BindingReport report;
    if (binding.Resolve(file.Schema(), report)) { return true; }
    const char* key = "sidecar";
    const char* what = "binding failed";
    if (report.unboundParameters.Size() > 0) { key = report.unboundParameters[0].AsCStr(); what = "parameter has no binding"; }
    else if (report.bindingsWithoutEntry.Size() > 0) { key = report.bindingsWithoutEntry[0].AsCStr(); what = "binding has no sidecar entry"; }
    else if (report.countMismatches.Size() > 0) { key = report.countMismatches[0].AsCStr(); what = "map count differs from the biome registry"; }
    else if (report.kindMismatches.Size() > 0) { key = report.kindMismatches[0].AsCStr(); what = "binding kind differs from the sidecar kind"; }
    err.Set(key, what);
    return false;
}

std::vector<std::pair<std::string, float>> HydrologyParameterStore::InitOnlyValues() const
{
    std::vector<std::pair<std::string, float>> out;
    if (!mLoaded) { return out; }
    const Dia::Attribute::AttributeSchema& schema = mFile->Schema();
    for (unsigned i = 0; i < schema.GetAttributeCount(); ++i)
    {
        const char* key = schema.GetAttributeByIndex(i).fullKey.AsCStr();
        if (ParameterRules::IsInitOnlyKey(key)) { out.emplace_back(key, mFile->Values().GetValue(Dia::Core::StringCRC(key))); }
    }
    return out;
}

void HydrologyParameterStore::CollectDeferred(const std::vector<std::pair<std::string, float>>& before)
{
    mDeferred.clear();
    const std::vector<std::pair<std::string, float>> after = InitOnlyValues();
    for (size_t i = 0; i < after.size() && i < before.size(); ++i)
    {
        if (after[i].second != before[i].second) { mDeferred.push_back(after[i].first); }
    }
}

bool HydrologyParameterStore::LoadInto(Dia::Attribute::ParameterFile& file, const std::string& text, ParamError& err)
{
    Dia::Attribute::ParamError perr;
    if (!file.Load(text.c_str(), kSidecarName, &mKeys, perr))
    {
        Copy(perr, err);
        return false;
    }
    for (const Json::Value& pack : mPacks)
    {
        ParamWarnings warn;
        if (!file.ApplyPack(pack, warn, perr))
        {
            Copy(perr, err);
            return false;
        }
        LogWarnings(warn);
    }
    return true;
}

bool HydrologyParameterStore::Load(IHydrologySidecarSource& source, const Draoi::HexWorld::BiomeRegistry& registry, ParamError& err)
{
    err.Clear();
    mDeferred.clear();
    mLoaded = false;
    mFile.reset();
    mProbe.reset();
    mBinding.reset();
    mSource = &source;
    mRegistry = &registry;
    mKeys.Build(registry);

    std::string text, error;
    if (!source.Read(text, error))
    {
        err.Set("sidecar", error.c_str());
        return false;
    }
    std::unique_ptr<Dia::Attribute::ParameterFile> file(new Dia::Attribute::ParameterFile());
    if (!LoadInto(*file, text, err)) { return false; }
    std::unique_ptr<Dia::Attribute::ParamBinding<HydrologyParameters>> binding(new Dia::Attribute::ParamBinding<HydrologyParameters>());
    if (!Bind(*binding, *file, err)) { return false; }
    std::unique_ptr<Dia::Attribute::ParameterFile> probe(new Dia::Attribute::ParameterFile());
    if (!LoadInto(*probe, text, err)) { return false; }

    mFile = std::move(file);
    mProbe = std::move(probe);
    mBinding = std::move(binding);
    mText = text;
    mLoaded = true;
    return true;
}

void HydrologyParameterStore::Snapshot(HydrologyParameters& out) const
{
    if (mLoaded) { mBinding->Snapshot(mFile->Values(), out); }
}

uint64_t HydrologyParameterStore::Hash() const
{
    return mLoaded ? mFile->Hash() : 0;
}

bool HydrologyParameterStore::CheckSet(const char* dottedKey, const Json::Value& value, ParamError& err)
{
    err.Clear();
    if (!mLoaded)
    {
        err.Set(dottedKey, "parameters are not loaded");
        return false;
    }
    Dia::Attribute::ParamError perr;
    const Dia::Core::StringCRC key(dottedKey);
    const bool known = mProbe->Schema().FindAttribute(key) != nullptr;
    const float before = known ? mProbe->Values().GetValue(key) : 0.0f;
    if (!mProbe->Set(key, value, perr))
    {
        Copy(perr, err);
        if (!known) { ParamError::Copy(err.key, sizeof(err.key), dottedKey); }
        return false;
    }
    mProbe->Set(key, Json::Value(static_cast<double>(before)), perr);   // revert: a queued set is not applied yet
    return true;
}

bool HydrologyParameterStore::Set(const char* dottedKey, const Json::Value& value, ParamError& err)
{
    err.Clear();
    if (!mLoaded)
    {
        err.Set(dottedKey, "parameters are not loaded");
        return false;
    }
    Dia::Attribute::ParamError perr;
    const Dia::Core::StringCRC key(dottedKey);
    if (!mFile->Set(key, value, perr))
    {
        Copy(perr, err);
        return false;
    }
    mProbe->Set(key, value, perr);   // keep the probe equal to the file
    return true;
}

bool HydrologyParameterStore::ApplyPack(const Json::Value& pack, std::vector<std::string>* warnings, ParamError& err)
{
    err.Clear();
    if (warnings != nullptr) { warnings->clear(); }
    if (!mLoaded)
    {
        err.Set("pack", "parameters are not loaded");
        return false;
    }
    mDeferred.clear();
    const std::vector<std::pair<std::string, float>> initBefore = InitOnlyValues();
    Dia::Attribute::ParamError perr;
    ParamWarnings warn;
    if (!mFile->ApplyPack(pack, warn, perr))
    {
        Copy(perr, err);
        return false;
    }
    CollectDeferred(initBefore);
    LogWarnings(warn);
    if (warnings != nullptr)
    {
        for (uint32_t i = 0; i < warn.items.Size(); ++i)
        {
            warnings->push_back(std::string(warn.items[i].key.AsCStr()) + ": " + warn.items[i].reason.AsCStr());
        }
    }
    ParamWarnings ignored;
    mProbe->ApplyPack(pack, ignored, perr);
    return true;
}

bool HydrologyParameterStore::Reload(ParamError& err)
{
    err.Clear();
    if (!mLoaded || mSource == nullptr)
    {
        err.Set("sidecar", "parameters are not loaded");
        return false;
    }
    mDeferred.clear();
    std::string text, error;
    if (!mSource->Read(text, error))
    {
        err.Set("sidecar", error.c_str());
        return false;
    }
    std::vector<const Json::Value*> packs;
    for (const Json::Value& p : mPacks) { packs.push_back(&p); }
    const Json::Value* const* packPtr = packs.empty() ? nullptr : packs.data();
    const uint32_t packCount = static_cast<uint32_t>(packs.size());

    // The probe goes first: a bad sidecar, or a binding the new schema breaks, must not touch the live file.
    Dia::Attribute::ParamError perr;
    ParamWarnings warn;
    if (!mProbe->Reload(text.c_str(), packPtr, packCount, warn, perr))
    {
        Copy(perr, err);
        return false;
    }
    std::unique_ptr<Dia::Attribute::ParamBinding<HydrologyParameters>> binding(new Dia::Attribute::ParamBinding<HydrologyParameters>());
    if (!Bind(*binding, *mProbe, err))
    {
        mProbe->Reload(mText.c_str(), packPtr, packCount, warn, perr);   // back in step with the live file
        return false;
    }
    const std::vector<std::pair<std::string, float>> initBefore = InitOnlyValues();
    ParamWarnings liveWarn;
    if (!mFile->Reload(text.c_str(), packPtr, packCount, liveWarn, perr))
    {
        Copy(perr, err);
        mProbe->Reload(mText.c_str(), packPtr, packCount, warn, perr);
        return false;
    }
    CollectDeferred(initBefore);
    LogWarnings(liveWarn);
    mBinding = std::move(binding);
    mText = text;
    return true;
}

bool HydrologyParameterStore::PreviewReload(std::vector<std::string>& deferredKeys, ParamError& err)
{
    err.Clear();
    deferredKeys.clear();
    if (!mLoaded || mSource == nullptr)
    {
        err.Set("sidecar", "parameters are not loaded");
        return false;
    }
    std::string text, error;
    if (!mSource->Read(text, error))
    {
        err.Set("sidecar", error.c_str());
        return false;
    }
    std::vector<const Json::Value*> packs;
    for (const Json::Value& p : mPacks) { packs.push_back(&p); }
    const Json::Value* const* packPtr = packs.empty() ? nullptr : packs.data();
    const uint32_t packCount = static_cast<uint32_t>(packs.size());

    // The probe takes the new text, is compared with the live file, then goes back in step with it.
    Dia::Attribute::ParamError perr;
    ParamWarnings warn;
    if (!mProbe->Reload(text.c_str(), packPtr, packCount, warn, perr))
    {
        Copy(perr, err);
        return false;
    }
    const Dia::Attribute::AttributeSchema& schema = mProbe->Schema();
    for (unsigned i = 0; i < schema.GetAttributeCount(); ++i)
    {
        const char* key = schema.GetAttributeByIndex(i).fullKey.AsCStr();
        if (!ParameterRules::IsInitOnlyKey(key)) { continue; }
        const Dia::Core::StringCRC crc(key);
        if (mFile->Schema().FindAttribute(crc) == nullptr) { continue; }
        if (mProbe->Values().GetValue(crc) != mFile->Values().GetValue(crc)) { deferredKeys.push_back(key); }
    }
    ParamWarnings ignored;
    mProbe->Reload(mText.c_str(), packPtr, packCount, ignored, perr);
    return true;
}

} // namespace Hydrology
} // namespace CoW
