#pragma once

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/ISection.h>

#include <string>

namespace Dia { namespace CellLayers { class CellLayerViewerDomain; } }
namespace CoW { class IWorldGenView; }

namespace CoW { namespace DebugSections {

// Shared `viewer` section (AC 9). Writes {"source": "<domain id>"}: the page renders the CellLayerViewerDomain's own
// state (already in the snapshot) in the strip and hides that domain's card, so the viewer state is sent once.
// The source string is the domain's _id (the page matches the domain map key, _displayName or _id).
// With a view set, the state also carries what the viewer domain does not know (HexWorld Viewer mockup v4):
//   systems [{name, ready, reason, layers[ids]}]  the loaded systems in picker order (the system level of the layer tree; a not-ready
//                                                 system's layers are greyed with the reason)
//   looks   [{id, label, kind: "float"|"bool", value, enabled, note, min?, max?}]  the LOOK block; ranges come from the view config
// Command `look {id, value}` sets one look live (value: number, or bool for a bool look); the page calls it, nothing else does.
// Command `select {x, y}` selects one cell on the view (IWorldGenView::SelectCell); card rows with a `command` post it (the weather card's Deepest low).
class ViewerSection : public Dia::VisualDebugger::ISection
{
public:
    static constexpr const char* kId = "viewer";

    explicit ViewerSection(std::string sourceDomainId, IWorldGenView* view = nullptr);
    explicit ViewerSection(const Dia::CellLayers::CellLayerViewerDomain& domain, IWorldGenView* view = nullptr);

    Dia::Core::StringCRC GetId() const override { return Dia::Core::StringCRC(kId); }
    const char* GetDisplayName() const override { return "Viewer"; }
    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;

    const std::string& Source() const { return mSource; }

private:
    std::string  mSource;
    IWorldGenView* mView = nullptr;   // non-owning; the owner clears the section before the view dies
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
