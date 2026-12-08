#pragma once

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/DebugSectionJson.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ISection.h>

#include <string>

namespace Cluiche { namespace AppFlow {

// Non-UI helpers that connect the DebugSectionRegistry to the debug panel page (debug-section-registry.md, AC 9).
// Kept free of Ultralight and module types so they can be unit-tested.

// Compact JSON for the page's updateSections(json): {"sections":[...],"descriptors":[...]}.
// Each section object is the tier-neutral WriteSectionRegistryJSON output plus a "key" (the section id string), which is
// the name cards list in "uses" and the id the page passes back to app.onCommand.
std::string BuildSectionsPayload(const Dia::VisualDebugger::DebugSectionRegistry& registry,
                                 const Dia::VisualDebugger::IToolRefResolver& resolver);

// Routes a panel command to the section whose id string hashes to a registered section. Returns true when a section
// handled it (ISection::OnCommand was called), false for an unknown id so the caller can fall through to domain routing.
// Null pointers and malformed argsJson never fail: bad args are passed as an empty object.
bool RouteSectionCommand(Dia::VisualDebugger::DebugSectionRegistry& registry,
                         const char* id, const char* cmd, const char* argsJson);

// Resolver that treats every reference as live. Systems supply real resolvers later.
class PermissiveToolRefResolver : public Dia::VisualDebugger::IToolRefResolver
{
public:
    bool IsResolved(Dia::VisualDebugger::ToolRefKind, Dia::Core::StringCRC) const override { return true; }
};

// Built-in "build" section: build configuration and application name. No commands.
class BuildSection : public Dia::VisualDebugger::ISection
{
public:
    static constexpr const char* kId = "build";

    Dia::Core::StringCRC GetId() const override { return Dia::Core::StringCRC(kId); }
    const char* GetDisplayName() const override { return "Build"; }
    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;
};

} } // namespace Cluiche::AppFlow

#endif // DIA_DEBUG
