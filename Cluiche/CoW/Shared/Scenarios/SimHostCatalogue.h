#pragma once
// SimHostCatalogue: the REAL command export as an ICommandCatalogue. Each registered sim-hosted name carries the help it was
// registered with (the same data announced to the DebugServer), including its params; this reads it back through
// SimQueryHost::GetHelp. Build one per validation pass: specs are cached and a name registered later is not seen by an
// earlier Find. SimPU only.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (ICommandCatalogue, AC 7).
#include "Catalogue.h"

#include <DiaDebugServer/SimQueryHost.h>

#include <map>
#include <string>

namespace CoW {
namespace Scenarios {

class SimHostCatalogue : public ICommandCatalogue
{
public:
    explicit SimHostCatalogue(const Dia::DebugServer::SimQueryHost& host) : mHost(host) {}

    const CommandSpec* Find(const std::string& command) const override;

private:
    const Dia::DebugServer::SimQueryHost&      mHost;
    mutable std::map<std::string, CommandSpec> mCache;
};

} // namespace Scenarios
} // namespace CoW
