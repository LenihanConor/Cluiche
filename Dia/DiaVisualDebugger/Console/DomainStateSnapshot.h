////////////////////////////////////////////////////////////////////////////////
// Filename: DomainStateSnapshot.h
// Description: Fixed-size POD carrying every domain's panel state JSON from the
//              producer (SimPU) to the consumer (Main) over a FrameStream, plus the
//              pure packer that fills it. The JSON is exactly what
//              BuildDomainStatesRoot produces (keyed by display name), serialised
//              compact. Packing is whole-domain: a domain that does not fit in the
//              budget is dropped entirely and the truncated flag is set, so the
//              JSON in the snapshot always parses.
//              The packer does no logging or metrics; the caller reports the result.
// Feature spec: docs/specs/applications/dia/systems/diadebugserver/domain-state-snapshots.md
////////////////////////////////////////////////////////////////////////////////
#pragma once

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/DiaDebugDomainRegistry.h>
#include <DiaVisualDebugger/Domain/ISchemaKeyResolver.h>
#include <DiaVisualDebugger/Domain/DebugSectionJson.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>

#include <cstdint>

namespace Dia
{
	namespace VisualDebugger
	{
		namespace Console
		{
			static constexpr uint32_t kMaxSnapshotBytes = 128 * 1024;

			static constexpr uint32_t kSnapshotFlagTruncated          = 1u << 0; // at least one domain dropped for budget
			static constexpr uint32_t kSnapshotFlagStaleDomainSkipped = 1u << 1; // reserved for the producer (domain skipped as stale)
			static constexpr uint32_t kSnapshotFlagSectionsDropped    = 1u << 2; // sections/descriptors block did not fit the budget; not packed

			// ~128 KB: heap-allocate, never place on the stack.
			struct DomainStateSnapshot
			{
				uint64_t simFrame = 0;
				uint32_t domainCount = 0;   // domains included in json
				uint32_t jsonBytes = 0;     // length of json (a terminating NUL is written only if there is room)
				uint32_t flags = 0;
				// Sections block {"sections":[...],"descriptors":[...]} at json[sectionsOffset, +sectionsBytes);
				// 0/0 when absent. Domain JSON stays at json[0, jsonBytes).
				uint32_t sectionsOffset = 0;
				uint32_t sectionsBytes = 0;
				char     json[kMaxSnapshotBytes];
			};

			struct PackResult
			{
				bool     truncated = false;
				uint32_t includedCount = 0;
				uint32_t droppedCount = 0;
				bool     sectionsDropped = false;
			};

			// Optional per-domain skip predicate (perf live control: a paused domain is not packed, so its
			// GetJSONState never runs). Receives the domain id (IDebugDomain::GetDomainId, the registry key).
			// Skipped domains count as neither included nor dropped.
			typedef bool (*SkipDomainFn)(void* ctx, Dia::Core::StringCRC domainId);

			// If sections and toolResolver are both non-null, a sections/descriptors block is packed after the
			// domain JSON and reserved from the same budget first. If it alone exceeds the budget it is not packed
			// and kSnapshotFlagSectionsDropped | kSnapshotFlagTruncated are set (result.sectionsDropped).
			// Null sections => output identical to a sections-less snapshot.
			// Overwrites out with a JSON object {"<displayName>": {state...}, ...} (same per-domain
			// content as BuildDomainStatesRoot). Total JSON length never exceeds
			// min(maxBytes, kMaxSnapshotBytes). Domains with a null display name are skipped
			// (not counted as dropped). Domains are tried in VisitAll order; a domain that does not
			// fit is dropped and later, smaller ones may still be included.
			PackResult PackDomainStates(const DiaDebugDomainRegistry& registry, const ISchemaKeyResolver* resolver,
									   uint64_t simFrame, DomainStateSnapshot& out,
									   uint32_t maxBytes = kMaxSnapshotBytes,
										   SkipDomainFn skip = nullptr, void* skipCtx = nullptr,
										   const DebugSectionRegistry* sections = nullptr,
										   const IToolRefResolver* toolResolver = nullptr);
		}
	}
}

#endif // DIA_DEBUG
