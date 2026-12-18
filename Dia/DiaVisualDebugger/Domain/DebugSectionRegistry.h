////////////////////////////////////////////////////////////////////////////////
// Filename: DebugSectionRegistry.h
// Description: Registry of shared debug panel sections (ISection). Sections are
//              registered once by the host; stable registration order; no hard
//              cap. Reports counts through IHealthReporter.
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
////////////////////////////////////////////////////////////////////////////////
#pragma once

#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>
#include <DiaObservation/Health/IHealthReporter.h>
#include <DiaVisualDebugger/Domain/ISection.h>

#include <DiaVisualDebugger/Domain/CardDescriptor.h>
#include <DiaVisualDebugger/Domain/SectionContribution.h>
#include <DiaVisualDebugger/Domain/ToolDescriptor.h>

#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Dia
{
    namespace VisualDebugger
    {
        ////////////////////////////////////////////////////////////////////////////////
        // DebugSectionRegistry
        //
        // Value type - not a singleton. Owned by the host that manages the panel.
        //
        // Duplicate policy: Register of an existing id returns false, logs
        // DIA_LOG_ERROR and keeps the first registration.
        ////////////////////////////////////////////////////////////////////////////////
        class DebugSectionRegistry : public Dia::Observation::Health::IHealthReporter
        {
        public:
            // Returns false (and logs) if the id is already registered.
            bool Register(ISection& section);

            // Returns false if the id is not registered.
            bool Unregister(Dia::Core::StringCRC id);

            // Returns nullptr if not registered.
            ISection* Find(Dia::Core::StringCRC id) const;

            // Visit every section in registration order. fn signature: void(ISection&).
            // Safe if fn calls Unregister (iterates a copy of the order; sections
            // unregistered mid-visit are skipped).
            template<typename Fn>
            void VisitAll(Fn&& fn) const;

            // Resolve a card's `uses` list. Found sections in declared order, missing
            // ids in declared order, repeated ids resolved once. Missing ids are
            // logged once per (cardId, id) pair. Never fails.
            ResolvedCard Resolve(const CardDescriptor& card) const;

            // Contributions (overlays / cell rows) kept per section in the order
            // contributed. False (logged) if the section is unknown or the
            // (owner, kind, id) triple already exists on that section.
            bool Contribute(Dia::Core::StringCRC sectionId, const SectionContribution& c);
            const std::vector<SectionContribution>& GetContributions(Dia::Core::StringCRC sectionId) const;
            // Removes the owner's contributions from every section; returns count removed.
            int RemoveContributions(Dia::Core::StringCRC owner);

            // Tool descriptors. False + error log if the system is already registered.
            bool RegisterDescriptor(const ToolDescriptor& descriptor);
            // Removes the descriptor and that system's contributions; false if unknown.
            bool UnregisterDescriptor(Dia::Core::StringCRC system);
            const ToolDescriptor* FindDescriptor(Dia::Core::StringCRC system) const;
            int GetDescriptorCount() const;

            // Visit descriptors in registration order. fn signature: void(const ToolDescriptor&).
            // Safe if fn calls UnregisterDescriptor (iterates a copy of the order).
            template<typename Fn>
            void VisitDescriptors(Fn&& fn) const;

            int GetCount() const;

            // Number of duplicate registrations rejected since construction / Clear.
            int GetRejectedDuplicateCount() const;

            void Clear();

            // IHealthReporter
            Dia::Core::StringCRC GetReporterName() const override;
            Dia::Observation::Health::Health Report() const override;

        private:
            std::vector<Dia::Core::StringCRC> mOrder;
            std::unordered_map<Dia::Core::StringCRC, ISection*> mById;
            int mRejectedDuplicates = 0;

            std::unordered_map<Dia::Core::StringCRC, std::vector<SectionContribution>> mContributions;
            std::vector<Dia::Core::StringCRC> mDescriptorOrder;
            std::unordered_map<Dia::Core::StringCRC, ToolDescriptor> mDescriptors;

            // Reported (cardId, sectionId) missing pairs, packed card<<32 | id.
            mutable std::unordered_set<unsigned long long> mReportedMissing;

            void ClearReportedFor(Dia::Core::StringCRC id);
        };

        template<typename Fn>
        void DebugSectionRegistry::VisitAll(Fn&& fn) const
        {
            const std::vector<Dia::Core::StringCRC> order = mOrder;
            for (const Dia::Core::StringCRC id : order)
            {
                auto it = mById.find(id);
                if (it != mById.end())
                {
                    fn(*it->second);
                }
            }
        }

        template<typename Fn>
        void DebugSectionRegistry::VisitDescriptors(Fn&& fn) const
        {
            const std::vector<Dia::Core::StringCRC> order = mDescriptorOrder;
            for (const Dia::Core::StringCRC system : order)
            {
                auto it = mDescriptors.find(system);
                if (it != mDescriptors.end())
                {
                    // Copy so fn may unregister the descriptor it is looking at.
                    const ToolDescriptor copy = it->second;
                    fn(copy);
                }
            }
        }

    } // namespace VisualDebugger
} // namespace Dia

#endif // DIA_DEBUG
