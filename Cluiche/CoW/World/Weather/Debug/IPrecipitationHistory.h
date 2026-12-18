#pragma once

#include <cstdint>

namespace CoW {
namespace Weather {

// Read-only interface to the precipitation history ring for drought detection.
// Supplies the last N weeks of precipitation values (newest last), including
// an optional appended pending week that is not yet in DiaCellHistory.
class IPrecipitationHistory
{
public:
	virtual ~IPrecipitationHistory() = default;

	// True if the precipitation layer is tracked in DiaCellHistory.
	virtual bool IsTracked() const = 0;

	// Number of weeks available (including the pending week if set).
	// Returns 0 if not tracked.
	virtual uint32_t RetainedWeeks() const = 0;

	// Number of cells in the grid.
	virtual uint32_t CellCount() const = 0;

	// Read one week's precipitation values (0 = newest, RetainedWeeks()-1 = oldest).
	// Returns false if weeksAgo >= RetainedWeeks() or not tracked.
	// out must point to CellCount() floats.
	virtual bool ReadWeek(uint32_t weeksAgo, float* out, uint32_t n) const = 0;
};

}  // namespace Weather
}  // namespace CoW
