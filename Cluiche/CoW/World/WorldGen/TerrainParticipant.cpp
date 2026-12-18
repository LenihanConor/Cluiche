#include "World/WorldGen/WorldGenerationModule.h"
#include "World/WorldGen/TerrainParticipant.h"

#include <DiaObservation/Log/DiaLog.h>

namespace CoW {

namespace
{
    using Draoi::HexWorld::WorldSize;
    constexpr uint64_t kMaxSeed = uint64_t(1) << 53;   // seeds travel through JSON doubles elsewhere: stay exact

    bool ParseSizeName(const std::string& name, WorldSize& out)
    {
        for (WorldSize s : { WorldSize::Small, WorldSize::Standard, WorldSize::Large })
        {
            if (name == Draoi::HexWorld::WorldSizeName(s)) { out = s; return true; }
        }
        return false;
    }

    std::string SizeNameOf(Draoi::HexWorld::GridDimensions dims)
    {
        for (WorldSize s : { WorldSize::Small, WorldSize::Standard, WorldSize::Large })
        {
            const Draoi::HexWorld::GridDimensions d = Draoi::HexWorld::WorldSizeDimensions(s);
            if (d.width == dims.width && d.height == dims.height) { return Draoi::HexWorld::WorldSizeName(s); }
        }
        return "Custom";
    }
}

Dia::Core::StringCRC TerrainParticipant::Kind() const { return Dia::Core::StringCRC("terrain"); }
Dia::Core::StringCRC TerrainParticipant::PackFormat() const { return Dia::Core::StringCRC::kZero; }
bool TerrainParticipant::IsReady(uint32_t worldRevision) const { return mModule.IsReady(worldRevision); }

bool TerrainParticipant::Apply(const Json::Value& rawPart, Draoi::HexWorld::AssetBundle::ApplyReport& report)
{
    if (!rawPart.isObject())
    {
        report.SetError("terrain part must be an object");
        return false;
    }
    const bool hasBaked = rawPart.isMember("baked");
    const bool hasPreset = rawPart.isMember("preset");
    if (hasBaked && hasPreset)
    {
        report.SetError("terrain part must hold either \"baked\" or \"preset\", not both");
        return false;
    }
    if (hasBaked && rawPart.size() > 1)
    {
        report.SetError("terrain \"baked\" must be the only key (a world document cannot also name a file)");
        return false;
    }
    if (!hasBaked && !hasPreset)
    {
        // Neither key: the part is the baked world DOCUMENT itself (what the bundle loader hands over). The session's own
        // import validation decides whether it is one; a non-world object is refused there, changing nothing.
        // With a job pool the parse, validation and hash run on a worker and the module adopts the world on a later update
        // (the loader's terrain signal stays Pending until then, and reports a failure there with the same text).
        const Json::Value reply = mModule.CanImportAsync() ? mModule.BeginImportWorldFromDocument(rawPart)
                                                           : mModule.ImportWorldFileFromDocument(rawPart);
        if (!reply.isObject() || !reply["success"].asBool())
        {
            const std::string why = reply.isObject() ? reply["error"].asString() : std::string("no reply");
            DIA_LOG_WARNING("WGEN", "TerrainParticipant: world document import refused: %s", why.c_str());
            report.SetError(WorldGenerationModule::DocumentImportFailureText(why).c_str());
            return false;
        }
        if (!reply["pending"].asBool())
            mModule.NotifyAction();   // adopted inline; a pending import notifies when the module adopts it
        return true;
    }

    if (hasBaked)
    {
        if (!rawPart["baked"].isString() || rawPart["baked"].asString().empty())
        {
            report.SetError("terrain \"baked\" must be a non-empty absolute file path");
            return false;
        }
        const Json::Value reply = mModule.ImportWorldFileFromPath(rawPart["baked"].asString());
        if (!reply.isObject() || !reply["success"].asBool())
        {
            const std::string why = reply.isObject() ? reply["error"].asString() : std::string("no reply");
            DIA_LOG_WARNING("WGEN", "TerrainParticipant: baked import refused: %s", why.c_str());
            report.SetError(("terrain baked import failed: " + (why.empty() ? std::string("unknown error") : why)).c_str());
            return false;
        }
        mModule.NotifyAction();
        return true;
    }

    // Preset form: validate seed and size first; the preset load is the one remaining step that can refuse, and it
    // refuses before changing anything, so a failure leaves the session as it was.
    const Json::Value& jsonSeed = rawPart["seed"];
    if (!rawPart.isMember("seed") || !jsonSeed.isUInt64() || jsonSeed.asUInt64() == 0 || jsonSeed.asUInt64() > kMaxSeed)
    {
        report.SetError("terrain \"seed\" must be an integer from 1 to 2^53");
        return false;
    }
    WorldSize size = WorldSize::Small;
    if (!rawPart.isMember("size") || !rawPart["size"].isString() || !ParseSizeName(rawPart["size"].asString(), size))
    {
        report.SetError("terrain \"size\" must be Small, Standard or Large");
        return false;
    }
    if (!rawPart["preset"].isString() || rawPart["preset"].asString().empty())
    {
        report.SetError("terrain \"preset\" must be a non-empty preset id");
        return false;
    }

    Draoi::HexWorld::WorldGenSession& session = mModule.GetSession();
    Json::Value load(Json::objectValue);
    load["id"] = rawPart["preset"];
    load["unlock"] = true;   // applying a part replaces the world, so a locked (imported) one does not block it
    const Json::Value loaded = session.PresetLoad(load);
    if (!loaded.isObject() || !loaded["success"].asBool())
    {
        const std::string why = loaded.isObject() ? loaded["error"].asString() : std::string("no reply");
        DIA_LOG_WARNING("WGEN", "TerrainParticipant: preset refused: %s", why.c_str());
        report.SetError(("terrain preset refused: " + (why.empty() ? std::string("unknown error") : why)).c_str());
        return false;
    }
    Json::Value sizeArgs(Json::objectValue);
    sizeArgs["size"] = Draoi::HexWorld::WorldSizeName(size);
    sizeArgs["unlock"] = true;
    const Json::Value sized = session.SetSize(sizeArgs);
    if (!sized.isObject() || !sized["success"].asBool())
    {
        DIA_LOG_WARNING("WGEN", "TerrainParticipant: preset size change refused: %s",
                        sized.isObject() ? sized["error"].asString().c_str() : "no reply");
    }
    Json::Value regen(Json::objectValue);
    regen["seed"] = jsonSeed;
    regen["unlock"] = true;
    const Json::Value regenerated = session.Regenerate(regen);
    if (!regenerated.isObject() || !regenerated["success"].asBool())
    {
        DIA_LOG_WARNING("WGEN", "TerrainParticipant: preset regenerate refused: %s",
                        regenerated.isObject() ? regenerated["error"].asString().c_str() : "no reply");
    }
    else
    {
        DIA_LOG_INFO("WGEN", "TerrainParticipant: applied preset %s", rawPart["preset"].asString().c_str());
    }
    mModule.NotifyAction();
    return true;
}

Json::Value TerrainParticipant::Capture() const
{
    const Draoi::HexWorld::WorldGenSession& session = mModule.GetSession();
    Json::Value out(Json::objectValue);

    if (session.Revision() > 0 && session.IsImported() && session.IsLocked())
    {
        out["source"] = "baked";
        out["id"] = mModule.GetTerrainBakedId();
        out["hash"] = mModule.GetWorldContentHash();
        out["size"] = SizeNameOf(session.Dimensions());
        return out;
    }
    if (!session.PresetId().empty() && !session.PresetModified())
    {
        out["source"] = "preset";
        out["preset"] = session.PresetId();
        out["seed"] = static_cast<Json::UInt64>(session.Seed());
        out["size"] = SizeNameOf(session.Dimensions());
        return out;
    }
    out["source"] = session.Revision() > 0 ? "edited" : "none";
    return out;
}

} // namespace CoW
