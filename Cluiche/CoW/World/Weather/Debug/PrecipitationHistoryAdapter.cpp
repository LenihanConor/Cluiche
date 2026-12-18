#include "PrecipitationHistoryAdapter.h"

#include <DiaCellHistory/CellHistoryRecorder.h>

namespace CoW {
namespace Weather {

PrecipitationHistoryAdapter::PrecipitationHistoryAdapter(
	const Dia::CellHistory::CellHistoryRecorder& recorder,
	Dia::Core::StringCRC layerId)
	: mRecorder(recorder)
	, mLayerId(layerId)
{
	// Force grid resolution so CellCount() works immediately
	const_cast<Dia::CellHistory::CellHistoryRecorder&>(mRecorder).ActiveGrid();
}

void PrecipitationHistoryAdapter::SetPendingWeek(const float* values, uint32_t n)
{
	mPendingValues = values;
	mPendingCount = n;
}

void PrecipitationHistoryAdapter::ClearPendingWeek()
{
	mPendingValues = nullptr;
	mPendingCount = 0;
}

bool PrecipitationHistoryAdapter::IsTracked() const
{
	return mRecorder.IsTracked(mLayerId);
}

uint32_t PrecipitationHistoryAdapter::RetainedWeeks() const
{
	if (!IsTracked())
		return 0;

	const uint32_t sampleCount = mRecorder.SampleCount();
	const uint32_t firstRetained = mRecorder.FirstRetained();
	const uint32_t retainedInRecorder = (sampleCount >= firstRetained) ? (sampleCount - firstRetained) : 0;
	const uint32_t pendingWeeks = (mPendingValues != nullptr) ? 1u : 0u;
	return retainedInRecorder + pendingWeeks;
}

uint32_t PrecipitationHistoryAdapter::CellCount() const
{
	return mRecorder.CellCount();
}

bool PrecipitationHistoryAdapter::ReadWeek(uint32_t weeksAgo, float* out, uint32_t n) const
{
	if (!IsTracked() || out == nullptr || n != CellCount())
		return false;

	const uint32_t retained = RetainedWeeks();
	if (weeksAgo >= retained)
		return false;

	// If a pending week is set, it is weeksAgo 0, and sampled weeks shift by one.
	if (mPendingValues != nullptr && weeksAgo == 0)
	{
		const uint32_t toCopy = (mPendingCount < n) ? mPendingCount : n;
		for (uint32_t i = 0; i < toCopy; ++i)
			out[i] = mPendingValues[i];
		for (uint32_t i = toCopy; i < n; ++i)
			out[i] = 0.0f;
		return true;
	}

	// Map weeksAgo to a sample index (newest sample = SampleCount() - 1).
	// If pending is set, shift weeksAgo by 1 before mapping.
	const uint32_t offset = (mPendingValues != nullptr) ? 1u : 0u;
	const uint32_t adjustedWeeksAgo = weeksAgo - offset;
	const uint32_t sampleCount = mRecorder.SampleCount();
	if (sampleCount == 0 || adjustedWeeksAgo >= sampleCount)
		return false;

	const uint32_t sample = sampleCount - 1 - adjustedWeeksAgo;
	const uint32_t firstRetained = mRecorder.FirstRetained();
	if (sample < firstRetained)
		return false;

	return mRecorder.CellValues(sample, mLayerId, out, n);
}

}  // namespace Weather
}  // namespace CoW
