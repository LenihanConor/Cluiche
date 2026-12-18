#pragma once
// The headless view of a scenario's setup: one setup line mapped to the typed SimRunner weather step a plan run carries
// (apply preset, set parameter, storm forcing). The SLOW_ GoogleTest and the agreement test (AC 19) read scenarios through
// this; a line with no typed step is reported unsupported, naming the command. Pure.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (HeadlessCommandSink, AC 19).
#include "Catalogue.h"

#include <DraoiHexWorldSimRunner/WorldSimAdapter.h>

#include <string>

namespace CoW {
namespace Scenarios {

// `catalogue` may be null (values are then typed by inference and positional values are refused). False with `error` for a
// malformed or incomplete line, an unresolved `<chosen>`, or a command with no typed step. `out` is untouched on failure.
bool MapSetupLine(const std::string& text, const ICommandCatalogue* catalogue,
                  Draoi::HexWorld::SimRunner::SetupCommand& out, std::string& error);

} // namespace Scenarios
} // namespace CoW
