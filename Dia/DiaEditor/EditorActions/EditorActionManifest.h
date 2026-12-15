#pragma once

#include <DiaEditor/EditorActions/EditorActionDescriptor.h>

namespace Dia
{
	namespace Editor
	{
		// Read-only view of a registered action (stored by value in the manifest)
		// Stores everything except the handler (not needed for manifest queries/serialisation)
		//
		// Params ownership: the entry owns its params copy in `params`. `meta.params` is NOT used
		// (always nullptr here) because a pointer into the entry's own storage would dangle when the
		// entry is copied or relocated inside the manifest. Use GetMeta(), which returns a meta whose
		// params/paramCount point at THIS entry's storage and is valid while this entry lives.
		struct EditorActionEntry
		{
			Dia::Core::StringCRC    name;
			CommandMeta             meta;                       // description/category/owner/effect/noArgs
			EditorActionParamSchema params;                     // owned copy of the param list
			DispatchThread          dispatchThread = DispatchThread::kMainThread;
			bool                    hasRiskCheck   = false;     // true when the action registered a riskCheck

			CommandMeta GetMeta() const
			{
				CommandMeta m = meta;
				m.paramCount  = params.params.Size();
				m.params      = (m.paramCount > 0) ? &params.params[0u] : nullptr;
				return m;
			}
		};

		// JSON for one entry: name + CommandMetaToJson (description/category/owner/noArgs/effect/params) +
		// hasRiskCheck (entry.hasRiskCheck). Reads params through entry.GetMeta().
		Json::Value EditorActionEntryToJson(const EditorActionEntry& entry);

		// Full manifest: all registered actions, queryable by name or owner
		class EditorActionManifest
		{
		public:
			static const unsigned int kMaxActions = 128;

			// Add an entry (called by registry on RegisterAction)
			void Add(const EditorActionEntry& entry);

			// Remove all entries for a given owner
			void RemoveByOwner(Dia::Core::StringCRC owner);

			// Query
			const EditorActionEntry* FindByName(Dia::Core::StringCRC name) const;
			unsigned int             GetCount() const;
			const EditorActionEntry& GetAt(unsigned int index) const;

		private:
			Dia::Core::Containers::DynamicArrayC<EditorActionEntry, kMaxActions> mEntries;
		};

	} // namespace Editor
} // namespace Dia
