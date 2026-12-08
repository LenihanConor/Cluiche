#include "Modules/DebugSections/ViewerSection.h"

#ifdef DIA_DEBUG

#include <DiaCellLayers/CellLayerViewerDomain.h>
#include <DiaObservation/Log/DiaLog.h>

#include <utility>

namespace CoW { namespace DebugSections {

ViewerSection::ViewerSection(std::string sourceDomainId)
    : mSource(std::move(sourceDomainId))
{}

ViewerSection::ViewerSection(const Dia::CellLayers::CellLayerViewerDomain& domain)
    : mSource(domain.GetDomainId().AsChar())
{}

void ViewerSection::GetJSONState(Json::Value& out)
{
    out = Json::Value(Json::objectValue);
    out["source"] = mSource;
}

void ViewerSection::OnCommand(Dia::Core::StringCRC, const Json::Value&)
{
    DIA_LOG_WARNING("CoW", "ViewerSection: no commands (the viewer domain card owns them), ignored");
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
