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
            return true;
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
            h.warnings = static_cast<unsigned int>(mRejectedDuplicates);
            if (mRejectedDuplicates > 0)
            {
                h.status = HealthStatus::kDegraded;
                h.reason = Dia::Core::StringCRC("DuplicateSectionRejected");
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
