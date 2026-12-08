////////////////////////////////////////////////////////////////////////////////
// Filename: DebugSectionRegistry.cpp
// Description: Implementation of DebugSectionRegistry.
////////////////////////////////////////////////////////////////////////////////
#include "DebugSectionRegistry.h"

#ifdef DIA_DEBUG

#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>

namespace Dia
{
    namespace VisualDebugger
    {
        bool DebugSectionRegistry::Register(ISection& section)
        {
            const Dia::Core::StringCRC id = section.GetId();

            if (mById.find(id) != mById.end())
            {
                ++mRejectedDuplicates;
                DIA_LOG_ERROR("DebugSection", "Section '%s' is already registered; keeping the first registration", section.GetDisplayName());
                return false;
            }

            mById[id] = &section;
            mOrder.push_back(id);
            ClearReportedFor(id);
            return true;
        }

        bool DebugSectionRegistry::Unregister(Dia::Core::StringCRC id)
        {
            auto it = mById.find(id);
            if (it == mById.end())
            {
                return false;
            }

            mById.erase(it);
            mOrder.erase(std::remove(mOrder.begin(), mOrder.end(), id), mOrder.end());
            ClearReportedFor(id);
            return true;
        }

        void DebugSectionRegistry::ClearReportedFor(Dia::Core::StringCRC id)
        {
            const unsigned long long idLow = static_cast<unsigned long long>(static_cast<unsigned int>(id.Value()));
            for (auto it = mReportedMissing.begin(); it != mReportedMissing.end();)
            {
                if ((*it & 0xFFFFFFFFull) == idLow) { it = mReportedMissing.erase(it); }
                else { ++it; }
            }
        }

        ResolvedCard DebugSectionRegistry::Resolve(const CardDescriptor& card) const
        {
            ResolvedCard result;
            std::unordered_set<Dia::Core::StringCRC> seen;
            for (const Dia::Core::StringCRC id : card.uses)
            {
                if (!seen.insert(id).second)
                {
                    continue;
                }

                auto it = mById.find(id);
                if (it != mById.end())
                {
                    result.sections.push_back(it->second);
                    continue;
                }

                result.missing.push_back(id);
                const unsigned long long key =
                    (static_cast<unsigned long long>(static_cast<unsigned int>(card.cardId.Value())) << 32) |
                    static_cast<unsigned long long>(static_cast<unsigned int>(id.Value()));
                if (mReportedMissing.insert(key).second)
                {
                    DIA_LOG_WARNING("DebugSection", "Card '%s' uses section '%s' which is not registered", card.cardId.AsChar(), id.AsChar());
                }
            }
            return result;
        }

        ISection* DebugSectionRegistry::Find(Dia::Core::StringCRC id) const
        {
            auto it = mById.find(id);
            return it != mById.end() ? it->second : nullptr;
        }

        int DebugSectionRegistry::GetCount() const
        {
            return static_cast<int>(mById.size());
        }

        int DebugSectionRegistry::GetRejectedDuplicateCount() const
        {
            return mRejectedDuplicates;
        }

        void DebugSectionRegistry::Clear()
        {
            mById.clear();
            mOrder.clear();
            mRejectedDuplicates = 0;
            mReportedMissing.clear();
        }

        Dia::Core::StringCRC DebugSectionRegistry::GetReporterName() const
        {
            return Dia::Core::StringCRC("DebugSectionRegistry");
        }

        Dia::Observation::Health::Health DebugSectionRegistry::Report() const
        {
            using namespace Dia::Observation::Health;

            Health h;
            h.errors = 0;
            h.warnings = static_cast<unsigned int>(mRejectedDuplicates) + static_cast<unsigned int>(mReportedMissing.size());
            if (mRejectedDuplicates > 0)
            {
                h.status = HealthStatus::kDegraded;
                h.reason = Dia::Core::StringCRC("DuplicateSectionRejected");
            }
            else if (!mReportedMissing.empty())
            {
                h.status = HealthStatus::kDegraded;
                h.reason = Dia::Core::StringCRC("CardSectionMissing");
            }
            else
            {
                h.status = HealthStatus::kOK;
                h.reason = Dia::Core::StringCRC("");
            }
            return h;
        }

    } // namespace VisualDebugger
} // namespace Dia

#endif // DIA_DEBUG
