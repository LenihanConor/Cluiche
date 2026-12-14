#include "World/WorldGen/WorldGenerationModule.h"   // first: RandomStream.h must precede windows.h (min/max macros)
#include "World/WorldGen/WorldGenTerrainSignal.h"

namespace CoW {

void WorldGenTerrainSignal::Arm()
{
    mArmedRevision = mModule != nullptr ? mModule->GetWorldRevision() : 0;
    mArmedReportRevision = mModule != nullptr ? mModule->GetSession().ReportRevision() : 0;
    if (mModule != nullptr) mModule->ClearImportFailure();
}

void WorldGenTerrainSignal::Settle()
{
    if (mModule != nullptr) mModule->SettleImport();
}

std::string WorldGenTerrainSignal::FailureText() const
{
    return mModule != nullptr ? mModule->ImportFailureText() : std::string();
}

ITerrainLoadSignal::Result WorldGenTerrainSignal::Poll()
{
    if (mModule == nullptr) return Result::Failed;
    if (mModule->IsImportPending()) return Result::Pending;                  // the worker has not delivered yet
    if (!mModule->ImportFailureText().empty()) return Result::Failed;      // the document import was refused after the arm
    const Draoi::HexWorld::WorldGenSession& session = mModule->GetSession();
    if (session.IsDirty() || session.IsGenerating()) return Result::Pending;
    // A run that finished after the arm and ended Failed is this request's failure, even when it adopted a candidate
    // (first generation with no previous world: revision + 1, state Failed).
    const bool failedSinceArm = session.State() == Draoi::HexWorld::WorldGenState::Failed
                             && session.ReportRevision() != mArmedReportRevision;
    if (failedSinceArm) return Result::Failed;
    if (session.Revision() > mArmedRevision) return Result::Complete;
    return Result::Pending;
}

uint32_t WorldGenTerrainSignal::WorldRevision() const
{
    return mModule != nullptr ? mModule->GetWorldRevision() : 0;
}

} // namespace CoW
