#include "DiaEditor/EditorActions/EditorActionRegistry.h"
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>

namespace Dia
{
	namespace Editor
	{
		EditorActionRegistry::EditorActionRegistry() = default;

		void EditorActionRegistry::Initialize()
		{
			mRegisteredCounter   = Dia::Observation::Metric::MetricRegistry::Instance()
			                          .RegisterCounter(Dia::Core::StringCRC("editor.actions_registered"));
			mDeregisteredCounter = Dia::Observation::Metric::MetricRegistry::Instance()
			                          .RegisterCounter(Dia::Core::StringCRC("editor.actions_deregistered"));
			mInitialized = true;
		}

		void EditorActionRegistry::Shutdown()
		{
			mHandlers.RemoveAll();
			mManifest  = EditorActionManifest{};
			mInitialized = false;
		}

		bool EditorActionRegistry::RegisterAction(const EditorActionDescriptor& descriptor)
		{
			if (descriptor.name == Dia::Core::StringCRC())
			{
				DIA_LOG_WARNING("EditorActionRegistry", "RegisterAction called with empty name — ignored");
				return false;
			}

			if (mManifest.FindByName(descriptor.name) != nullptr)
			{
				DIA_LOG_WARNING("EditorActionRegistry", "Duplicate action name — ignored");
				return false;
			}

			if (descriptor.dispatchThread == DispatchThread::kCallerThread
			    && descriptor.meta.effect != Dia::API::CommandEffect::kObserve)
			{
				DIA_LOG_ERROR("EditorActionRegistry", "RegisterAction rejected '%s': kCallerThread actions must be kObserve",
				              descriptor.name.AsChar() ? descriptor.name.AsChar() : "?");
				return false;
			}

			if (descriptor.meta.paramCount > EditorActionParamSchema::kMaxParams
			    || (descriptor.meta.paramCount > 0 && descriptor.meta.params == nullptr))
			{
				DIA_LOG_ERROR("EditorActionRegistry", "RegisterAction rejected '%s': invalid param list (max %u)",
				              descriptor.name.AsChar() ? descriptor.name.AsChar() : "?",
				              EditorActionParamSchema::kMaxParams);
				return false;
			}

			// Add handler entry (parallel to manifest)
			HandlerEntry he;
			he.name    = descriptor.name;
			he.handler = descriptor.handler;
			mHandlers.Add(he);

			// Add handler-free entry to manifest (entry owns its params copy)
			EditorActionEntry entry;
			entry.name            = descriptor.name;
			entry.meta            = descriptor.meta;
			entry.meta.params     = nullptr;
			entry.meta.paramCount = 0;
			for (unsigned int i = 0; i < descriptor.meta.paramCount; ++i)
				entry.params.params.Add(descriptor.meta.params[i]);
			entry.dispatchThread  = descriptor.dispatchThread;
			mManifest.Add(entry);

			// Cross-register with DiaAPI JSON command path.
			// Params are not propagated: the caller-owned array need not outlive this call (task 6 revisits).
			if (descriptor.handler)
			{
				Dia::API::CommandInfoJson info;
				info.name            = descriptor.name;
				info.meta            = descriptor.meta;
				info.meta.params     = nullptr;
				info.meta.paramCount = 0;
				info.callback        = descriptor.handler;
				Dia::API::RegisterCommandJson(info);
			}

			if (mRegisteredCounter)
				mRegisteredCounter->Inc();

			DIA_LOG_INFO("EditorActionRegistry", "Registered action");
			return true;
		}

		void EditorActionRegistry::DeregisterActionsForOwner(Dia::Core::StringCRC owner)
		{
			unsigned int removed = 0;

			// Remove from mHandlers
			unsigned int i = 0;
			while (i < mHandlers.Size())
			{
				const EditorActionEntry* entry = mManifest.FindByName(mHandlers[i].name);
				if (entry && entry->meta.owner != nullptr && Dia::Core::StringCRC(entry->meta.owner) == owner)
				{
					mHandlers.RemoveAt(i);
					++removed;
				}
				else
				{
					++i;
				}
			}

			mManifest.RemoveByOwner(owner);

			if (removed > 0 && mDeregisteredCounter)
			{
				for (unsigned int r = 0; r < removed; ++r)
					mDeregisteredCounter->Inc();
			}

			DIA_LOG_INFO("EditorActionRegistry", "Deregistered actions for owner");
		}

		Json::Value EditorActionRegistry::ExecuteAction(Dia::Core::StringCRC name, const Json::Value& params)
		{
			for (unsigned int i = 0; i < mHandlers.Size(); ++i)
			{
				if (mHandlers[i].name == name)
				{
					if (mHandlers[i].handler)
						return mHandlers[i].handler(params);

					Json::Value err;
					err["success"] = false;
					err["reason"]  = "no_handler";
					return err;
				}
			}

			DIA_LOG_ERROR("EditorActionRegistry", "ExecuteAction called with unknown action name");
			Json::Value err;
			err["success"] = false;
			err["reason"]  = "unknown_action";
			return err;
		}

		const EditorActionManifest& EditorActionRegistry::GetManifest() const
		{
			return mManifest;
		}

	} // namespace Editor
} // namespace Dia
