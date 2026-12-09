#pragma once

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/ISection.h>

#include <string>

namespace Dia { namespace CellLayers { class CellLayerViewerDomain; } }

namespace CoW { namespace DebugSections {

// Shared `viewer` section (AC 9). Writes only {"source": "<domain id>"}: the page renders the CellLayerViewerDomain's own
// state (already in the snapshot) in the strip and hides that domain's card, so the viewer state is sent once.
// The source string is the domain's _id (the page matches the domain map key, _displayName or _id).
class ViewerSection : public Dia::VisualDebugger::ISection
{
public:
    static constexpr const char* kId = "viewer";

    explicit ViewerSection(std::string sourceDomainId);
    explicit ViewerSection(const Dia::CellLayers::CellLayerViewerDomain& domain);

    Dia::Core::StringCRC GetId() const override { return Dia::Core::StringCRC(kId); }
    const char* GetDisplayName() const override { return "Viewer"; }
    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;

    const std::string& Source() const { return mSource; }

private:
    std::string mSource;
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
