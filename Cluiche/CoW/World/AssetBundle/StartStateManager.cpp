#include "StartStateManager.h"

#include <DiaAttribute/AssetEnvelope.h>

using namespace Draoi::HexWorld::AssetBundle;

namespace CoW {

StartStateManager::StartStateManager(const StartStateSeams& seams) : mSeams(seams) {}

void StartStateManager::Log(BundleLogLevel level, const std::string& text) const
{
    if (mSeams.log) mSeams.log(level, text);
}

bool StartStateManager::Load(const std::string& id, std::string& error)
{
    auto refuse = [&](const std::string& reason)
    {
        error = reason;
        Log(BundleLogLevel::Warning, "start state refused: " + reason);
        return false;
    };

    IWorldAssetParticipant* participant = mSeams.registry ? mSeams.registry->Find(mSeams.kinds.startState) : nullptr;
    if (!participant) return refuse("no start-state participant");
    if (!mSeams.terrain || !mSeams.terrain->IsBaked()) return refuse("terrain is not baked: bake it first");
    if (!participant->IsReady(mSeams.terrain->WorldRevision())) return refuse("start-state system is not ready");

    if (id.empty() || id.find('/') != std::string::npos || id.find('\\') != std::string::npos || id.find("..") != std::string::npos)
        return refuse("invalid start state id '" + id + "'");

    const std::string path = StartStatePath(id);
    std::string text;
    if (!mSeams.files || !mSeams.files->Read(path, text)) return refuse("cannot read start state '" + path + "'");
    Json::Value doc;
    Json::Reader reader;
    if (!reader.parse(text, doc) || !doc.isObject()) return refuse("start state '" + path + "' is not a JSON object");

    const Dia::Attribute::EnvelopeSpec spec{ Dia::Core::StringCRC(StartStateKind().formatId), mSeams.kinds.packVersion };
    const Dia::Attribute::EnvelopeResult env = Dia::Attribute::CheckEnvelope(doc, spec);
    if (!Dia::Attribute::EnvelopeLoads(env.status)) return refuse("start state '" + path + "': " + env.message);

    const Json::Value& hash = doc["world"]["hash"];
    if (!hash.isString() || hash.asString() != mSeams.terrain->ContentHash())
        return refuse("start state '" + id + "' does not match the loaded terrain");

    ApplyReport report;
    const bool ok = SafeApply(*participant, doc, report);
    for (const std::string& w : report.mWarnings) Log(BundleLogLevel::Warning, "start state " + id + ": " + w);
    if (!ok || !report.mError.empty())
    {
        error = "start state '" + id + "' refused: " + (report.mError.empty() ? std::string("apply failed") : report.mError);
        Log(BundleLogLevel::Error, error);
        return false;
    }
    mCurrent = id;
    mApplied = CaptureOrNull(*participant);   // baseline for unsaved detection
    Log(BundleLogLevel::Info, "start state loaded: " + id);
    return true;
}

Json::Value StartStateManager::CaptureOrNull(Draoi::HexWorld::AssetBundle::IWorldAssetParticipant& participant)
{
    try
    {
        return participant.Capture();
    }
    catch (const std::exception&)
    {
        return Json::Value();
    }
}

void StartStateManager::MarkSaved(const std::string& id, const Json::Value& capture)
{
    mCurrent = id;
    mApplied = capture;
}

void StartStateManager::ResetBaseline()
{
    mCurrent.clear();
    IWorldAssetParticipant* participant = mSeams.registry ? mSeams.registry->Find(mSeams.kinds.startState) : nullptr;
    mApplied = participant ? CaptureOrNull(*participant) : Json::Value();
}

void StartStateManager::Clear()
{
    if (!mCurrent.empty()) Log(BundleLogLevel::Info, "start state forgotten: " + mCurrent + " (cells unchanged)");
    mCurrent.clear();
    // The edits stay in the world but no longer count as unsaved work against a bundle.
    IWorldAssetParticipant* participant = mSeams.registry ? mSeams.registry->Find(mSeams.kinds.startState) : nullptr;
    mApplied = participant ? CaptureOrNull(*participant) : Json::Value();
}

} // namespace CoW
