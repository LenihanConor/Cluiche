#include "Debug/DebugSections/ViewerSection.h"

#ifdef DIA_DEBUG

#include "World/WorldGen/IWorldGenView.h"

#include <DiaCellLayers/CellLayerViewerDomain.h>
#include <DiaObservation/Log/DiaLog.h>

#include <utility>

namespace CoW { namespace DebugSections {

ViewerSection::ViewerSection(std::string sourceDomainId, IWorldGenView* view)
    : mSource(std::move(sourceDomainId))
    , mView(view)
{}

ViewerSection::ViewerSection(const Dia::CellLayers::CellLayerViewerDomain& domain, IWorldGenView* view)
    : mSource(domain.GetDomainId().AsChar())
    , mView(view)
{}

void ViewerSection::GetJSONState(Json::Value& out)
{
    out = Json::Value(Json::objectValue);
    out["source"] = mSource;
    if (mView == nullptr)
        return;

    // Systems: layer rows grouped by owner in registration order.
    Json::Value& systems = out["systems"] = Json::Value(Json::arrayValue);
    mView->ListLayers([&systems](const Draoi::HexWorld::HexWorldView::LayerInfo& l) {
        Json::Value* sys = nullptr;
        for (Json::Value& s : systems)
        {
            if (s["name"].asString() == l.owner)
            {
                sys = &s;
                break;
            }
        }
        if (sys == nullptr)
        {
            Json::Value s(Json::objectValue);
            s["name"] = l.owner;
            s["ready"] = true;
            s["reason"] = "";
            s["layers"] = Json::Value(Json::arrayValue);
            systems.append(s);
            sys = &systems[systems.size() - 1u];
        }
        (*sys)["layers"].append(l.id);
        if (!l.enabled)
        {
            (*sys)["ready"] = false;
            (*sys)["reason"] = l.reason;
        }
    });

    Json::Value& looks = out["looks"] = Json::Value(Json::arrayValue);
    mView->ListLooks([&looks](const Draoi::HexWorld::HexWorldView::LookInfo& l) {
        Json::Value e(Json::objectValue);
        e["id"] = l.id;
        e["label"] = l.label;
        e["kind"] = l.isBool ? "bool" : "float";
        e["value"] = l.value;
        e["enabled"] = l.enabled;
        e["note"] = l.note;
        if (l.hasRange && !l.isBool)
        {
            e["min"] = l.min;
            e["max"] = l.max;
        }
        looks.append(e);
    });
}

void ViewerSection::OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args)
{
    if (cmd == Dia::Core::StringCRC("look"))
    {
        const bool valueOk = args.isObject() && (args["value"].isNumeric() || args["value"].isBool());
        if (mView != nullptr && valueOk && args["id"].isString())
        {
            const float value = args["value"].isBool() ? (args["value"].asBool() ? 1.0f : 0.0f) : args["value"].asFloat();
            if (!mView->SetLook(args["id"].asCString(), value))
                DIA_LOG_WARNING("CoW", "ViewerSection: look '%s' is not a known look, ignored", args["id"].asCString());
        }
        else
        {
            DIA_LOG_WARNING("CoW", "ViewerSection: look needs a view and {id, value}, ignored");
        }
        return;
    }
    if (cmd == Dia::Core::StringCRC("select"))
    {
        const bool argsOk = args.isObject() && args["x"].isIntegral() && args["y"].isIntegral();
        if (mView != nullptr && argsOk)
        {
            if (!mView->SelectCell(args["x"].asInt(), args["y"].asInt()))
                DIA_LOG_WARNING("CoW", "ViewerSection: select (%d, %d) is outside the grid or the viewer is not built, ignored",
                                args["x"].asInt(), args["y"].asInt());
        }
        else
        {
            DIA_LOG_WARNING("CoW", "ViewerSection: select needs a view and integer {x, y}, ignored");
        }
        return;
    }
    DIA_LOG_WARNING("CoW", "ViewerSection: unknown command (the viewer domain card owns the others), ignored");
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
