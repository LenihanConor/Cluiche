// Weather testbed run table (Feature 3): the weather plan R1-R7 as a SimRunner RunPlan, game data over the generic runner.
// Which run feeds which check follows each check's test number (headless-runner.md, "The test plan"); the performance runs
// P1 and P2 are not part of the SLOW_ verdict plan.
#pragma once

#include <DraoiHexWorldSimRunner/CheckRegistry.h>
#include <DraoiHexWorldSimRunner/RunPlan.h>

#include <cstdint>

namespace CoW {
namespace WeatherTestbed {

// The two curated world ids (the baked bundle ids once a bundle source serves them).
constexpr const char* kWorldCoastRange = "coast_range";
constexpr const char* kWorldDryInterior = "dry_interior";

constexpr uint32_t kSpinUpWeeks = 52;
// Run R4's storm: the real storm path (a one-week storm influence seeds the carried pressure anomaly, which then advects and
// decays on its own), the same impulse the showcase and the shipped storm scenario drop.
constexpr double   kStormStrength = 1.0;
constexpr uint32_t kStormRadius = 3;
constexpr uint32_t kStormRunWeeks = 23;     // one landing week plus 22 weeks to watch

// R1..R7 with their setup, executor and feeds. `stormCell` is run R4's storm cell (ChooseStormCell on the coast world).
Draoi::HexWorld::SimRunner::RunPlan BuildRunPlan(uint32_t stormCell);

// Adds the 31 weather checks to `registry`.
void RegisterChecks(Draoi::HexWorld::SimRunner::CheckRegistry& registry);

}  // namespace WeatherTestbed
}  // namespace CoW
