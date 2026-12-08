////////////////////////////////////////////////////////////////////////////////
// Filename: DebugSectionJson.cpp
// Description: Implementation of the section / descriptor JSON export.
////////////////////////////////////////////////////////////////////////////////
#include "DebugSectionJson.h"

#ifdef DIA_DEBUG

#include <DiaObservation/Log/DiaLog.h>

#include <vector>

namespace Dia
{
    namespace VisualDebugger
    {
        namespace
        {
            Json::Value MakeRef(const ToolRef& ref)
            {
                Json::Value v(Json::objectValue);
                v["id"] = Json::Value(static_cast<Json::UInt>(ref.id.Value()));
                v["label"] = ref.label;
                return v;
            }

            const char* KindName(ToolRefKind kind)
            {
                switch (kind)
                {
                case ToolRefKind::kLayer:   return "layer";
                case ToolRefKind::kParam:   return "param";
                case ToolRefKind::kCommand: return "command";
                case ToolRefKind::kMetric:  return "metric";
                }
                return "unknown";
            }

            // Appends resolved refs to `resolved`; dead refs to `unresolved`. Returns dead count.
            int Split(const std::vector<ToolRef>& refs, ToolRefKind kind, const IToolRefResolver& resolver,
                      Json::Value& resolved, Json::Value& unresolved)
            {
                int dead = 0;
                for (const ToolRef& ref : refs)
                {
                    if (resolver.IsResolved(kind, ref.id))
                    {
                        resolved.append(MakeRef(ref));
                    }
                    else
                    {
                        Json::Value v(Json::objectValue);
                        v["kind"] = KindName(kind);
                        v["id"] = Json::Value(static_cast<Json::UInt>(ref.id.Value()));
                        v["label"] = ref.label;
                        unresolved.append(v);
                        ++dead;
                    }
                }
                return dead;
            }

            Json::Value PlainList(const std::vector<ToolRef>& refs)
            {
                Json::Value arr(Json::arrayValue);
                for (const ToolRef& ref : refs)
                {
                    arr.append(MakeRef(ref));
                }
                return arr;
            }
        }

        void WriteToolDescriptorJSON(const ToolDescriptor& d, const IToolRefResolver& resolver, Json::Value& out)
        {
            out = Json::Value(Json::objectValue);
            out["system"] = Json::Value(static_cast<Json::UInt>(d.system.Value()));
            out["systemName"] = d.system.AsChar();

            Json::Value layers(Json::arrayValue);
            Json::Value params(Json::arrayValue);
            Json::Value commands(Json::arrayValue);
            Json::Value metrics(Json::arrayValue);
            Json::Value unresolved(Json::arrayValue);

            int dead = 0;
            dead += Split(d.layers,   ToolRefKind::kLayer,   resolver, layers,   unresolved);
            dead += Split(d.params,   ToolRefKind::kParam,   resolver, params,   unresolved);
            dead += Split(d.commands, ToolRefKind::kCommand, resolver, commands, unresolved);
            dead += Split(d.metrics,  ToolRefKind::kMetric,  resolver, metrics,  unresolved);

            out["layers"] = layers;
            out["params"] = params;
            out["commands"] = commands;
            out["metrics"] = metrics;
            out["overlays"] = PlainList(d.overlays);
            out["cellRows"] = PlainList(d.cellRows);
            out["unresolved"] = unresolved;

            if (dead > 0)
            {
                DIA_LOG_WARNING("DebugSection", "Tool descriptor for system '%s' has %d unresolved reference(s)", d.system.AsChar(), dead);
            }
        }

        void WriteSectionRegistryJSON(const DebugSectionRegistry& r, Json::Value& out)
        {
            out = Json::Value(Json::objectValue);
            Json::Value sections(Json::arrayValue);

            r.VisitAll([&](ISection& section) {
                Json::Value s(Json::objectValue);
                s["id"] = Json::Value(static_cast<Json::UInt>(section.GetId().Value()));
                s["key"] = section.GetId().AsChar();   // string id: what cards list in "uses" and the page passes back to app.onCommand
                s["name"] = section.GetDisplayName();

                Json::Value state(Json::nullValue);
                section.GetJSONState(state);
                s["state"] = state;

                Json::Value contributions(Json::arrayValue);
                for (const SectionContribution& c : r.GetContributions(section.GetId()))
                {
                    Json::Value cj(Json::objectValue);
                    cj["owner"] = Json::Value(static_cast<Json::UInt>(c.owner.Value()));
                    cj["kind"] = (c.kind == ContributionKind::kOverlay) ? "overlay" : "cellRow";
                    cj["id"] = Json::Value(static_cast<Json::UInt>(c.id.Value()));
                    cj["label"] = c.label;
                    contributions.append(cj);
                }
                s["contributions"] = contributions;
                sections.append(s);
            });

            out["sections"] = sections;
        }

        void WriteDescriptorsJSON(const DebugSectionRegistry& r, const IToolRefResolver& resolver, Json::Value& out)
        {
            out = Json::Value(Json::objectValue);
            Json::Value descriptors(Json::arrayValue);

            r.VisitDescriptors([&](const ToolDescriptor& d) {
                Json::Value dj;
                WriteToolDescriptorJSON(d, resolver, dj);
                descriptors.append(dj);
            });

            out["descriptors"] = descriptors;
        }

    } // namespace VisualDebugger
} // namespace Dia

#endif // DIA_DEBUG
