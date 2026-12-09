#include <DraoiHexWorldView/HexWorldViewConfig.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaValueSchema/ValueSchemaService.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>

namespace Draoi
{
namespace HexWorld
{

namespace
{
    std::string Lower(const char* s)
    {
        std::string out = s ? s : "";
        for (char& c : out) { c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
        return out;
    }

    struct Resolver
    {
        const Json::Value&                          config;
        const char*                                 file;
        const HexWorldOfferSource*                  sources;
        uint32_t                                    sourceCount;
        const Dia::ValueSchema::ValueSchemaService* schema;
        const std::vector<std::string>&             reserved;
        HexWorldViewConfigResult&                   out;

        void Report(ViewConfigIssue issue, bool isError, const std::string& message)
        {
            out.diagnostics.push_back({ issue, isError, message });
            if (isError) { DIA_LOG_ERROR("HexWorld", "%s", message.c_str()); }
            else { DIA_LOG_WARNING("HexWorld", "%s", message.c_str()); }
        }

        bool FindOffer(const char* id, uint32_t& sourceIndex, uint32_t& offerIndex, FieldOffer& offer) const
        {
            for (uint32_t s = 0; s < sourceCount; ++s)
            {
                if (sources[s].offer == nullptr) { continue; }
                const uint32_t n = sources[s].offer->OfferCount();
                for (uint32_t i = 0; i < n; ++i)
                {
                    const FieldOffer o = sources[s].offer->OfferAt(i);
                    if (o.id != nullptr && std::string(o.id) == id) { sourceIndex = s; offerIndex = i; offer = o; return true; }
                }
            }
            return false;
        }

        bool IsReserved(const std::string& key) const
        {
            return std::find(reserved.begin(), reserved.end(), key) != reserved.end();
        }

        void ResolveEntry(const Json::Value& e, uint32_t index, const std::string& sidecarFor)
        {
            if (!e.isObject() || !e["id"].isString() || e["id"].asString().empty())
            {
                Report(ViewConfigIssue::BadEntry, true, std::string(file) + ": fields[" + std::to_string(index) + "] has no string id");
                return;
            }
            const std::string id  = e["id"].asString();
            const std::string key = e["key"].isString() ? e["key"].asString() : id;

            const Dia::ValueSchema::ValueInfo* info = nullptr;
            if (schema != nullptr)
            {
                if (!sidecarFor.empty())
                {
                    info = schema->Find(Dia::Core::StringCRC(sidecarFor.c_str()), Dia::Core::StringCRC(key.c_str()));
                }
                if (info == nullptr) { info = schema->FindEvent(Dia::Core::StringCRC(key.c_str())); }
            }
            if (info != nullptr && info->mKind != Dia::ValueSchema::ValueKind::Field)
            {
                Report(ViewConfigIssue::EventEntrySkipped, false,
                       std::string(file) + ": '" + id + "' is a sidecar " + (info->mKind == Dia::ValueSchema::ValueKind::Event ? "event" : "non-field") +
                       " entry, not a layer; skipped");
                return;
            }

            uint32_t sourceIndex = 0, offerIndex = 0;
            FieldOffer offer{};
            if (!FindOffer(id.c_str(), sourceIndex, offerIndex, offer))
            {
                Report(ViewConfigIssue::UnknownOfferId, true, std::string(file) + ": config names unknown offer id '" + id + "'");
                return;
            }
            if (out.FindLayer(id.c_str()) != nullptr)
            {
                Report(ViewConfigIssue::DuplicateLayerId, false, std::string(file) + ": layer '" + id + "' listed twice, later entry ignored");
                return;
            }

            HexWorldViewLayer l;
            l.id          = id;
            if (!sidecarFor.empty()) { l.schemaKey = sidecarFor + "/" + key; }
            l.sourceIndex = sourceIndex;
            l.offerIndex  = offerIndex;
            l.kind        = offer.kind;
            l.ownerName   = sources[sourceIndex].ownerName ? sources[sourceIndex].ownerName : "";
            l.group       = e["group"].isString() ? e["group"].asString() : (offer.group ? offer.group : "");

            // Sidecar first; the config fills only what the sidecar lacks.
            std::string hotkey;
            l.fromSidecar = (info != nullptr);
            if (info != nullptr && info->mLabel.Length() > 0) { l.label = info->mLabel.AsCStr(); }
            else if (e["label"].isString()) { l.label = e["label"].asString(); }
            else { l.label = id; }

            if (info != nullptr && info->mHasMin && info->mHasMax)
            {
                l.hasRange = true; l.min = static_cast<float>(info->mMin); l.max = static_cast<float>(info->mMax);
            }
            else if (e["min"].isNumeric() && e["max"].isNumeric())
            {
                l.hasRange = true; l.min = e["min"].asFloat(); l.max = e["max"].asFloat();
            }
            if (info != nullptr && info->mHasDefault) { l.hasDefault = true; l.defaultValue = static_cast<float>(info->mDefaultNumber); }
            else if (e["default"].isNumeric()) { l.hasDefault = true; l.defaultValue = e["default"].asFloat(); }

            if (info != nullptr && info->mUi["ramp"].isString()) { l.ramp = info->mUi["ramp"].asString(); }
            else if (e["ramp"].isString()) { l.ramp = e["ramp"].asString(); }

            if (info != nullptr && info->mUi["hotkey"].isString()) { hotkey = Lower(info->mUi["hotkey"].asCString()); }
            else if (e["hotkey"].isString()) { hotkey = Lower(e["hotkey"].asCString()); }

            if (!hotkey.empty())
            {
                if (IsReserved(hotkey))
                {
                    Report(ViewConfigIssue::ReservedHotkey, false,
                           std::string(file) + ": hotkey '" + hotkey + "' on '" + id + "' is a reserved camera key, refused (layer stays in the picker)");
                    hotkey.clear();
                }
                else
                {
                    for (const HexWorldViewLayer& prev : out.layers)
                    {
                        if (prev.hotkey == hotkey)
                        {
                            Report(ViewConfigIssue::DuplicateHotkey, false,
                                   std::string(file) + ": hotkey '" + hotkey + "' on '" + id + "' already used by '" + prev.id + "', first wins");
                            hotkey.clear();
                            break;
                        }
                    }
                }
            }
            l.hotkey = hotkey;
            out.layers.push_back(l);
        }

        void QualifyDuplicateLabels()
        {
            std::map<std::string, std::vector<size_t>> byLabel;
            for (size_t i = 0; i < out.layers.size(); ++i) { byLabel[out.layers[i].label].push_back(i); }
            for (const auto& kv : byLabel)
            {
                bool differentOwners = false;
                for (size_t i : kv.second)
                {
                    if (out.layers[i].ownerName != out.layers[kv.second[0]].ownerName) { differentOwners = true; }
                }
                if (!differentOwners) { continue; }
                for (size_t i : kv.second)
                {
                    if (!out.layers[i].ownerName.empty()) { out.layers[i].label += " (" + out.layers[i].ownerName + ")"; }
                }
            }
        }

        void ResolveTweakable(const char* key, const std::string& sidecarFor, HexWorldViewTweakable& t)
        {
            const Dia::ValueSchema::ValueInfo* info = nullptr;
            if (schema != nullptr && !sidecarFor.empty())
            {
                info = schema->Find(Dia::Core::StringCRC(sidecarFor.c_str()), Dia::Core::StringCRC(key));
            }
            const Json::Value& cfg = config["tweakables"][key];
            float value = 0.0f; bool has = false;
            if (info != nullptr && info->mHasDefault) { value = static_cast<float>(info->mDefaultNumber); has = true; }
            if (info != nullptr && info->mHasMin && info->mHasMax)
            {
                t.hasRange = true; t.min = static_cast<float>(info->mMin); t.max = static_cast<float>(info->mMax);
            }
            if (cfg.isNumeric()) { value = cfg.asFloat(); has = true; }
            else if (cfg.isObject())
            {
                if (cfg["value"].isNumeric()) { value = cfg["value"].asFloat(); has = true; }
                if (!t.hasRange && cfg["min"].isNumeric() && cfg["max"].isNumeric())
                {
                    t.hasRange = true; t.min = cfg["min"].asFloat(); t.max = cfg["max"].asFloat();
                }
            }
            if (has && t.hasRange) { value = std::min(std::max(value, t.min), t.max); }
            t.present = has;
            t.value   = has ? value : 0.0f;
        }
    };
}

uint32_t HexWorldViewConfigResult::Count(ViewConfigIssue issue) const
{
    uint32_t n = 0;
    for (const ViewConfigDiagnostic& d : diagnostics) { if (d.issue == issue) { ++n; } }
    return n;
}

uint32_t HexWorldViewConfigResult::ErrorCount() const
{
    uint32_t n = 0;
    for (const ViewConfigDiagnostic& d : diagnostics) { if (d.isError) { ++n; } }
    return n;
}

const HexWorldViewLayer* HexWorldViewConfigResult::FindLayer(const char* id) const
{
    for (const HexWorldViewLayer& l : layers) { if (l.id == id) { return &l; } }
    return nullptr;
}

std::vector<std::string> HexWorldViewConfig::DefaultReservedKeys()
{
    return { "w", "a", "s", "d", "q", "e", "+", "-", "home", "up", "down", "left", "right" };
}

HexWorldViewConfigResult HexWorldViewConfig::LoadFromJson(const Json::Value& config, const char* fileName,
                                                          const HexWorldOfferSource* sources, uint32_t sourceCount,
                                                          const Dia::ValueSchema::ValueSchemaService* schema,
                                                          const std::vector<std::string>& reservedKeys)
{
    HexWorldViewConfigResult out;
    const char* file = fileName ? fileName : "<view config>";
    Resolver r{ config, file, sources, sourceCount, schema, reservedKeys, out };

    const std::string sidecarFor  = config["sidecar"].isString() ? config["sidecar"].asString() : "";
    const std::string tweakFor    = config["tweakables_sidecar"].isString() ? config["tweakables_sidecar"].asString() : "";
    out.terrainShade = config["terrain_shade"].isBool() && config["terrain_shade"].asBool();

    const Json::Value& fields = config["fields"];
    if (fields.isArray())
    {
        for (Json::ArrayIndex i = 0; i < fields.size(); ++i) { r.ResolveEntry(fields[i], i, sidecarFor); }
    }
    r.QualifyDuplicateLabels();

    r.ResolveTweakable("transition_ms",  tweakFor, out.tweakables.transitionMs);
    r.ResolveTweakable("shade_strength", tweakFor, out.tweakables.shadeStrength);
    r.ResolveTweakable("overlay_alpha",  tweakFor, out.tweakables.overlayAlpha);
    r.ResolveTweakable("marker_scale",   tweakFor, out.tweakables.markerScale);

    if (out.layers.empty())
    {
        r.Report(ViewConfigIssue::NoLayers, true, std::string(file) + ": config resolved to no layers");
    }
    out.loaded = !out.layers.empty();
    return out;
}

HexWorldViewConfigResult HexWorldViewConfig::LoadFromFile(const char* path,
                                                          const HexWorldOfferSource* sources, uint32_t sourceCount,
                                                          const Dia::ValueSchema::ValueSchemaService* schema,
                                                          const std::vector<std::string>& reservedKeys)
{
    std::ifstream in(path ? path : "");
    if (!in.good())
    {
        HexWorldViewConfigResult out;
        const std::string msg = std::string(path ? path : "") + ": view config unreadable";
        out.diagnostics.push_back({ ViewConfigIssue::FileUnreadable, true, msg });
        DIA_LOG_ERROR("HexWorld", "%s", msg.c_str());
        return out;
    }
    Json::Value root;
    Json::CharReaderBuilder b;
    std::string errs;
    if (!Json::parseFromStream(b, in, &root, &errs))
    {
        HexWorldViewConfigResult out;
        const std::string msg = std::string(path) + ": view config parse error: " + errs;
        out.diagnostics.push_back({ ViewConfigIssue::ParseError, true, msg });
        DIA_LOG_ERROR("HexWorld", "%s", msg.c_str());
        return out;
    }
    return LoadFromJson(root, path, sources, sourceCount, schema, reservedKeys);
}

} // namespace HexWorld
} // namespace Draoi
