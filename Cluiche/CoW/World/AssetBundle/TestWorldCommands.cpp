#include "TestWorldCommands.h"

#include "TestWorldRecipes.h"

#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaObservation/Log/DiaLog.h>

#include <utility>

namespace CoW {

namespace {
    namespace Bake = Draoi::HexWorld::SimRunner::Bake;

    constexpr const char* kCategory = "cow.world";
    constexpr const char* kOwner    = "HexWorldAssetBundleModule";
    constexpr const char* kLog      = "WAS";

    Json::Value Fail(const std::string& error, const char* field = nullptr)
    {
        Json::Value r(Json::objectValue);
        r["success"] = false;
        r["error"] = error;
        if (field != nullptr) r["field"] = field;
        return r;
    }

    Json::Value ResultsJson(const Bake::PrecheckReport& report)
    {
        Json::Value list(Json::arrayValue);
        for (unsigned i = 0; i < report.results.Size(); ++i)
        {
            const Bake::PrecheckResult& p = report.results[i];
            Json::Value e(Json::objectValue);
            const char* name = Bake::PrecheckName(p.id);
            e["id"] = name ? name : "?";
            e["passed"] = p.passed;
            e["measured"] = p.measured;
            e["threshold"] = p.threshold;
            e["margin"] = p.margin;
            list.append(e);
        }
        return list;
    }
}

TestWorldCommands::TestWorldCommands(TestWorldBaker& baker, AcceptedWorldFn accepted)
    : mBaker(baker), mAccepted(std::move(accepted))
{
}

bool TestWorldCommands::Register(Debug::ISimCommandHost& host)
{
    using Dia::API::ValueParam;
    static const ValueParam kBakeParams[] = {
        { "id", "string", true, kBakeIdDescription },
        { "overwrite", "bool", false, kBakeOverwriteDescription } };

    Debug::SimCommandEntry entries[2];
    entries[0].name = kListName;
    entries[0].kind = Debug::EntryKind::kQuery;
    entries[0].help.meta.description = kListDescription;
    entries[0].help.meta.category = kCategory;
    entries[0].help.meta.owner = kOwner;
    entries[0].help.meta.noArgs = true;
    entries[0].handler = [this](const Json::Value& args) { return HandleList(args); };

    entries[1].name = kBakeName;
    entries[1].kind = Debug::EntryKind::kCommand;
    entries[1].help.meta.description = kBakeDescription;
    entries[1].help.meta.category = kCategory;
    entries[1].help.meta.owner = kOwner;
    entries[1].help.meta.params = kBakeParams;
    entries[1].help.meta.paramCount = 2;
    entries[1].help.meta.effect = Dia::API::CommandEffect::kControl;
    entries[1].handler = [this](const Json::Value& args) { return HandleBake(args); };

    const bool ok = mSet.RegisterAll(host, entries, 2, kOwner);
    if (ok) DIA_LOG_INFO(kLog, "WAS: %s and %s registered", kListName, kBakeName);
    return ok;
}

Json::Value TestWorldCommands::HandleList(const Json::Value&)
{
    Json::Value r(Json::objectValue);
    r["success"] = true;
    Json::Value worlds(Json::arrayValue);
    for (const TestWorldListRow& row : mBaker.List())
    {
        Json::Value e(Json::objectValue);
        e["id"] = row.id;
        e["displayName"] = row.displayName;
        e["preset"] = row.preset;
        e["seed"] = static_cast<Json::UInt64>(row.seed);
        e["size"] = "Small";
        Json::Value checks(Json::arrayValue);
        for (const std::string& c : row.prechecks) checks.append(c);
        e["prechecks"] = checks;
        e["baked"] = row.baked;
        e["terrainHash"] = row.terrainHash;
        if (const Bake::Recipe* recipe = FindTestWorldRecipe(row.id)) e["loadSequence"] = TestWorldBaker::LoadSequenceFor(*recipe);
        worlds.append(e);
    }
    r["worlds"] = worlds;
    return r;
}

Json::Value TestWorldCommands::HandleBake(const Json::Value& args)
{
    if (!args.isObject()) {
        const std::string err = "args: must be an object {id, overwrite?}";
        DIA_LOG_WARNING(kLog, "test world bake refused: %s", err.c_str());
        return Fail(err, "args");
    }
    const Json::Value& id = args["id"];
    if (!id.isString() || id.asString().empty()) {
        const std::string err = "id: required, one of: " + TestWorldRecipeIds();
        DIA_LOG_WARNING(kLog, "test world bake refused: %s", err.c_str());
        return Fail(err, "id");
    }
    bool overwrite = false;
    if (args.isMember("overwrite"))
    {
        if (!args["overwrite"].isBool()) {
            const std::string err = "overwrite: must be true or false";
            DIA_LOG_WARNING(kLog, "test world bake refused: %s", err.c_str());
            return Fail(err, "overwrite");
        }
        overwrite = args["overwrite"].asBool();
    }
    if (FindTestWorldRecipe(id.asString()) == nullptr) {
        const std::string err = "id: unknown test world '" + id.asString() + "'; valid ids: " + TestWorldRecipeIds();
        DIA_LOG_WARNING(kLog, "test world bake refused: %s", err.c_str());
        return Fail(err, "id");
    }

    AcceptedWorld accepted;
    std::string why;
    if (!mAccepted || !mAccepted(accepted, why)) {
        const std::string err = "world: " + (why.empty() ? std::string("no accepted world") : why);
        DIA_LOG_WARNING(kLog, "test world bake refused: %s", err.c_str());
        return Fail(err, "world");
    }

    const TestWorldBakeResult result = mBaker.Bake(id.asString(), accepted, overwrite);

    Json::Value r(Json::objectValue);
    r["success"] = result.ok;
    r["id"] = id.asString();
    if (!result.windText.empty())
    {
        r["windRadians"] = result.windRadians;
        r["windLatitude"] = result.windLatitude;
        r["windEastWestTie"] = result.windIsEastWestTie;
        r["wind"] = result.windText;
    }
    if (result.prechecksRan) r["prechecks"] = ResultsJson(result.report);
    if (!result.ok)
    {
        r["error"] = result.error;
        if (!result.field.empty()) r["field"] = result.field;
        r["bakedWritten"] = result.bakedWritten;
        return r;
    }
    r["oldHash"] = result.oldHash;
    r["newHash"] = result.newHash;
    r["bakedPath"] = result.bakedPath;
    r["bundlePath"] = result.bundlePath;
    return r;
}

} // namespace CoW
