#include "PackManager.h"

#include <DiaAttribute/AssetEnvelope.h>

#include <algorithm>

using namespace Draoi::HexWorld::AssetBundle;

namespace CoW {

namespace {
    bool ValidId(const std::string& id)
    {
        return !id.empty() && id.find('/') == std::string::npos && id.find('\\') == std::string::npos
            && id.find("..") == std::string::npos;
    }

    bool EndsWith(const std::string& s, const std::string& suffix)
    {
        return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
    }

    bool ParseDoc(const std::string& text, Json::Value& doc)
    {
        Json::Reader reader;
        return reader.parse(text, doc) && doc.isObject();
    }
}

PackManager::PackManager(const PackManagerSeams& seams) : mSeams(seams) {}

void PackManager::Log(BundleLogLevel level, const std::string& text) const
{
    if (mSeams.log) mSeams.log(level, text);
}

Dia::Core::StringCRC PackManager::KindCrc(PackKind kind) const
{
    switch (kind)
    {
    case PackKind::Weather: return mSeams.kinds.weather;
    case PackKind::Ecology: return mSeams.kinds.ecology;
    default:                return mSeams.kinds.hydro;
    }
}

IWorldAssetParticipant* PackManager::Participant(PackKind kind) const
{
    return mSeams.registry ? mSeams.registry->Find(KindCrc(kind)) : nullptr;
}

std::string PackManager::StatusText() const
{
    for (const std::string& id : mCurrent)
        if (!id.empty()) return "custom";
    return std::string();
}

std::vector<PackListEntry> PackManager::List(PackKind kind)
{
    std::vector<PackListEntry> out;
    const PackKindInfo& info = kPackKindTable[static_cast<size_t>(kind)];
    IWorldAssetParticipant* participant = Participant(kind);
    if (!participant || !mSeams.files) return out;

    const HexWorldAssetBundle::AssetKind& row = PackKindRow(kind);
    const std::string ext = row.match;
    for (const std::string& path : mSeams.files->List(HexWorldAssetBundle::RootRelativeFolder(row)))
    {
        if (!EndsWith(path, ext)) continue;
        const size_t slash = path.find_last_of("/\\");
        const std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
        const std::string id = file.substr(0, file.size() - ext.size());
        if (id.empty()) continue;

        std::string text;
        Json::Value doc;
        if (!mSeams.files->Read(path, text) || !ParseDoc(text, doc))
        {
            Log(BundleLogLevel::Warning, std::string(info.name) + " pack '" + path + "' is unreadable: skipped in list");
            continue;
        }
        const Dia::Attribute::EnvelopeSpec spec{ participant->PackFormat(), mSeams.kinds.packVersion };
        const Dia::Attribute::EnvelopeResult env = Dia::Attribute::CheckEnvelope(doc, spec);
        if (!Dia::Attribute::EnvelopeLoads(env.status))
        {
            Log(BundleLogLevel::Warning, std::string(info.name) + " pack '" + path + "': " + env.message + ": skipped in list");
            continue;
        }
        PackListEntry entry;
        entry.id = id;
        entry.displayName = doc["displayName"].isString() ? doc["displayName"].asString() : id;
        out.push_back(entry);
    }
    std::sort(out.begin(), out.end(), [](const PackListEntry& a, const PackListEntry& b) { return a.id < b.id; });
    return out;
}

bool PackManager::ApplyDoc(PackKind kind, const Json::Value& doc, const char* what, std::string& error)
{
    IWorldAssetParticipant* participant = Participant(kind);
    const PackKindInfo& info = kPackKindTable[static_cast<size_t>(kind)];
    if (!participant)
    {
        error = std::string("no participant for ") + info.name;
        Log(BundleLogLevel::Warning, error);
        return false;
    }
    ApplyReport report;
    const bool ok = SafeApply(*participant, doc, report);
    for (const std::string& w : report.mWarnings)
        Log(BundleLogLevel::Warning, std::string(info.name) + " " + what + ": " + w);
    if (!ok || !report.mError.empty())
    {
        error = std::string(info.name) + " " + what + " refused: " + (report.mError.empty() ? std::string("apply failed") : report.mError);
        Log(BundleLogLevel::Error, error);
        return false;
    }
    return true;
}

bool PackManager::Capture(PackKind kind, Json::Value& out, std::string& error) const
{
    IWorldAssetParticipant* participant = Participant(kind);
    if (!participant)
    {
        error = std::string("no participant for ") + kPackKindTable[static_cast<size_t>(kind)].name;
        return false;
    }
    try
    {
        out = participant->Capture();
    }
    catch (const std::exception& e)
    {
        error = std::string(kPackKindTable[static_cast<size_t>(kind)].name) + " capture failed: " + e.what();
        return false;
    }
    return true;
}

void PackManager::RecordApplied(PackKind kind, const std::string& loadedBasedOn)
{
    Json::Value capture;
    std::string ignored;
    if (!Capture(kind, capture, ignored)) capture = Json::Value();
    mApplied[static_cast<size_t>(kind)] = capture;
    mLoadedBasedOn[static_cast<size_t>(kind)] = loadedBasedOn;
}

void PackManager::ResetBaseline(PackKind kind)
{
    mCurrent[static_cast<size_t>(kind)].clear();
    RecordApplied(kind, std::string());
}

void PackManager::MarkSaved(PackKind kind, const std::string& id, const Json::Value& capture)
{
    mCurrent[static_cast<size_t>(kind)] = id;
    mApplied[static_cast<size_t>(kind)] = capture;
    mLoadedBasedOn[static_cast<size_t>(kind)] = capture.isObject() && capture["basedOn"].isString() ? capture["basedOn"].asString() : std::string();
}

bool PackManager::Load(PackKind kind, const std::string& id, std::string& error)
{
    const PackKindInfo& info = kPackKindTable[static_cast<size_t>(kind)];
    IWorldAssetParticipant* participant = Participant(kind);
    if (!participant)
    {
        error = std::string("no participant for ") + info.name;
        Log(BundleLogLevel::Warning, error);
        return false;
    }
    if (!ValidId(id))
    {
        error = "invalid pack id '" + id + "'";
        Log(BundleLogLevel::Warning, error);
        return false;
    }
    const HexWorldAssetBundle::AssetKind& row = PackKindRow(kind);
    const std::string path = HexWorldAssetBundle::RootRelativeFolder(row) + "/" + id + row.match;
    std::string text;
    Json::Value doc;
    if (!mSeams.files || !mSeams.files->Read(path, text))
    {
        error = "cannot read pack '" + path + "'";
        Log(BundleLogLevel::Warning, error);
        return false;
    }
    if (!ParseDoc(text, doc))
    {
        error = "pack '" + path + "' is not a JSON object";
        Log(BundleLogLevel::Warning, error);
        return false;
    }
    const Dia::Attribute::EnvelopeSpec spec{ participant->PackFormat(), mSeams.kinds.packVersion };
    const Dia::Attribute::EnvelopeResult env = Dia::Attribute::CheckEnvelope(doc, spec);
    if (!Dia::Attribute::EnvelopeLoads(env.status))
    {
        error = "pack '" + path + "': " + env.message;
        Log(BundleLogLevel::Warning, error);
        return false;
    }
    if (!ApplyDoc(kind, doc, "pack", error)) return false;
    mCurrent[static_cast<size_t>(kind)] = id;
    RecordApplied(kind, doc["basedOn"].isString() ? doc["basedOn"].asString() : std::string());
    Log(BundleLogLevel::Info, std::string(info.name) + " pack loaded: " + id);
    return true;
}

bool PackManager::Clear(PackKind kind, std::string& error)
{
    const PackKindInfo& info = kPackKindTable[static_cast<size_t>(kind)];
    Json::Value empty(Json::objectValue);
    Dia::Attribute::WriteEnvelope(empty, PackKindRow(kind).formatId, mSeams.kinds.packVersion);
    if (!ApplyDoc(kind, empty, "defaults", error)) return false;
    mCurrent[static_cast<size_t>(kind)].clear();
    RecordApplied(kind, std::string());
    Log(BundleLogLevel::Info, std::string(info.name) + " pack cleared: defaults applied");
    return true;
}

} // namespace CoW
