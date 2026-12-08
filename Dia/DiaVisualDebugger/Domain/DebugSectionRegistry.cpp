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
            mContributions.erase(id);
            ClearReportedFor(id);
            return true;
        }

        bool DebugSectionRegistry::Contribute(Dia::Core::StringCRC sectionId, const SectionContribution& c)
        {
            if (mById.find(sectionId) == mById.end())
            {
                DIA_LOG_WARNING("DebugSection", "Contribution '%s' from '%s' targets section '%s' which is not registered",
                    c.id.AsChar(), c.owner.AsChar(), sectionId.AsChar());
                return false;
            }

            std::vector<SectionContribution>& list = mContributions[sectionId];
            for (const SectionContribution& existing : list)
            {
                if (existing.owner == c.owner && existing.kind == c.kind && existing.id == c.id)
                {
                    DIA_LOG_WARNING("DebugSection", "Duplicate contribution '%s' from '%s' on section '%s'; keeping the first",
                        c.id.AsChar(), c.owner.AsChar(), sectionId.AsChar());
                    return false;
                }
            }

            list.push_back(c);
            return true;
        }

        const std::vector<SectionContribution>& DebugSectionRegistry::GetContributions(Dia::Core::StringCRC sectionId) const
        {
            static const std::vector<SectionContribution> sEmpty;
            auto it = mContributions.find(sectionId);
            return it != mContributions.end() ? it->second : sEmpty;
        }

        int DebugSectionRegistry::RemoveContributions(Dia::Core::StringCRC owner)
        {
            int removed = 0;
            for (auto& entry : mContributions)
            {
                std::vector<SectionContribution>& list = entry.second;
                const size_t before = list.size();
                list.erase(std::remove_if(list.begin(), list.end(),
                    [owner](const SectionContribution& c) { return c.owner == owner; }), list.end());
                removed += static_cast<int>(before - list.size());
            }
            return removed;
        }

        bool DebugSectionRegistry::RegisterDescriptor(const ToolDescriptor& descriptor)
        {
            if (mDescriptors.find(descriptor.system) != mDescriptors.end())
            {
                DIA_LOG_ERROR("DebugSection", "Tool descriptor for system '%s' is already registered; keeping the first", descriptor.system.AsChar());
                return false;
            }

            mDescriptors[descriptor.system] = descriptor;
            mDescriptorOrder.push_back(descriptor.system);
            return true;
        }

        bool DebugSectionRegistry::UnregisterDescriptor(Dia::Core::StringCRC system)
        {
            auto it = mDescriptors.find(system);
            if (it == mDescriptors.end())
            {
                return false;
            }

            mDescriptors.erase(it);
            mDescriptorOrder.erase(std::remove(mDescriptorOrder.begin(), mDescriptorOrder.end(), system), mDescriptorOrder.end());
            RemoveContributions(system);
            return true;
        }

        const ToolDescriptor* DebugSectionRegistry::FindDescriptor(Dia::Core::StringCRC system) const
        {
            auto it = mDescriptors.find(system);
            return it != mDescriptors.end() ? &it->second : nullptr;
        }

        int DebugSectionRegistry::GetDescriptorCount() const
        {
            return static_cast<int>(mDescriptors.size());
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
            mContributions.clear();
            mDescriptors.clear();
            mDescriptorOrder.clear();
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
