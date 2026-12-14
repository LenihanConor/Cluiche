// A5 hydrology test helper: executors for unit tests (Feature 1 passes).
// Ships with the library (no gtest dependency).
// Alias header: re-exports Weather test executors for hydrology tests.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/water-pipeline.md
#pragma once

#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>

namespace Draoi::HexWorld::Hydrology::Testing {

using Draoi::HexWorld::Weather::Testing::FixedRangeExecutor;
using Draoi::HexWorld::Weather::Testing::ReverseRangeExecutor;

} // Draoi::HexWorld::Hydrology::Testing
