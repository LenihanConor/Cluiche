#pragma once

#include "IPrecipitationHistory.h"

#include <DiaCore/CRC/StringCRC.h>

namespace Dia {
namespace CellHistory {
	class CellHistoryRecorder;
}
}

namespace CoW {
namespace Weather {

// Adapter over DiaCellHistory that implements IPrecipitationHistory for the
// weather.precipitation layer. Supports appending a pending week (the just-
// committed week that the driver has not yet sampled into the recorder).
class PrecipitationHistoryAdapter : public IPrecipitationHistory
{
public:
	explicit PrecipitationHistoryAdapter(
		const Dia::CellHistory::CellHistoryRecorder& recorder,
		Dia::Core::StringCRC layerId);

	~PrecipitationHistoryAdapter() override = default;

	// Set the pending week (newest, not yet in the recorder). Pass nullptr to clear.
	// When set, it becomes weeksAgo 0 and sampled weeks shift by one.
	void SetPendingWeek(const float* values, uint32_t n);
	void ClearPendingWeek();

	// IPrecipitationHistory implementation
	bool IsTracked() const override;
	uint32_t RetainedWeeks() const override;
	uint32_t CellCount() const override;
	bool ReadWeek(uint32_t weeksAgo, float* out, uint32_t n) const override;

private:
	const Dia::CellHistory::CellHistoryRecorder& mRecorder;
	Dia::Core::StringCRC mLayerId;
	const float* mPendingValues = nullptr;
	uint32_t mPendingCount = 0;
};

}  // namespace Weather
}  // namespace CoW
