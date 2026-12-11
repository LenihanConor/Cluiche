#pragma once
// WeatherTestbedCard: the WeatherTestbed stage card's declared shared-section dependencies and the feed of the `world`
// section's detail rows (Feature 1, plan row 33). Plain functions; the card itself (row 18) hosts the controls.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (card, shared sections).
#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/CardDescriptor.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include "Debug/DebugSections/WorldSection.h"
#include "Testbeds/WeatherTestbed/WeatherTestbedCardModel.h"

namespace CoW {

class WeatherTestbedModule;

namespace WeatherTestbedCard {

constexpr const char* kCardId = "WeatherTestbed";
constexpr const char* kDescription = WeatherTestbedCardModel::kDescription;   // AC 24: <= 80 chars
constexpr const char* kBaselineNote = WeatherTestbedCardModel::kBaselineNote;

// uses = world, clock, health, viewer.
Dia::VisualDebugger::CardDescriptor MakeDescriptor();

// Resolves the descriptor against the registry; logs a warning naming each missing section.
Dia::VisualDebugger::ResolvedCard Resolve(const Dia::VisualDebugger::DebugSectionRegistry& registry);

// Overlay for the `world` section: bundle id, size, hash (hex), revision from the module's last Ready bundle (owner rows
// kept until one is Ready) plus the baseline note. Runs on the Sim PU, reading the module on the same PU.
DebugSections::WorldDataAugment MakeWorldAugment(const WeatherTestbedModule& module);

} // namespace WeatherTestbedCard
} // namespace CoW

#endif // DIA_DEBUG
