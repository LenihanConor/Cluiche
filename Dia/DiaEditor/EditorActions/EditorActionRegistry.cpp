#include "DiaEditor/EditorActions/EditorActionRegistry.h"
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <cstring>
#include <memory>
#include <vector>

namespace Dia
{
	namespace Editor
	{
		EditorActionRegistry::EditorActionRegistry() = default;

		EditorActionRegistry::~EditorActionRegistry()
		{
			for (unsigned int i = 0; i < mHandlers.Size(); ++i)
				Dia::API::UnregisterCommandJson(mHandlers[i].name);
		}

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
			// DiaAPI points at this registry's param copies and handlers: drop its entries before they go.
			for (unsigned int i = 0; i < mHandlers.Size(); ++i)
				Dia::API::UnregisterCommandJson(mHandlers[i].name);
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
			he.riskCheck = descriptor.riskCheck;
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
			entry.hasRiskCheck    = static_cast<bool>(descriptor.riskCheck);
			mManifest.Add(entry);

			// Cross-register with DiaAPI JSON command path. DiaAPI keeps the params pointer, so it gets a copy this
			// registry owns (in the handler entry) and frees after the command is unregistered.
			if (descriptor.handler)
			{
				Dia::API::CommandInfoJson info;
				info.name            = descriptor.name;
				info.meta            = descriptor.meta;
				info.meta.params     = nullptr;
				info.meta.paramCount = 0;
				if (descriptor.meta.paramCount > 0)
				{
					mHandlers[mHandlers.Size() - 1].apiParams = std::make_shared<const std::vector<Dia::API::ValueParam>>(
						descriptor.meta.params, descriptor.meta.params + descriptor.meta.paramCount);
					info.meta.params     = mHandlers[mHandlers.Size() - 1].apiParams->data();
					info.meta.paramCount = descriptor.meta.paramCount;
				}
				info.callback        = descriptor.handler;
				info.riskCheck       = descriptor.riskCheck;
				if (!Dia::API::RegisterCommandJson(info))
				{
					DIA_LOG_WARNING("EditorActionRegistry", "DiaAPI RegisterCommandJson failed for '%s'",
					                descriptor.name.AsChar() ? descriptor.name.AsChar() : "?");
				}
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
					// Drop the DiaAPI entry too, or it keeps the dead owner's captured state
					// and blocks re-registration on reload.
					Dia::API::UnregisterCommandJson(mHandlers[i].name);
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
						err["error"]   = "no_handler";
					return err;
				}
			}

			DIA_LOG_ERROR("EditorActionRegistry", "ExecuteAction called with unknown action name");
			Json::Value err;
			err["success"] = false;
			err["reason"]  = "unknown_action";
			err["error"]   = "unknown_action";
			return err;
		}

		Dia::API::CommandRisk EditorActionRegistry::CheckActionRisk(Dia::Core::StringCRC name, const Json::Value& params)
		{
			Dia::API::CommandRisk result;
			for (unsigned int i = 0; i < mHandlers.Size(); ++i)
			{
				if (mHandlers[i].name != name)
					continue;
				if (!mHandlers[i].riskCheck)
					return result;
				try
				{
					result = mHandlers[i].riskCheck(params);
				}
				catch (...)
				{
					DIA_LOG_ERROR("EditorActionRegistry", "Risk check for '%s' threw; treating the call as risky",
					              name.AsChar() ? name.AsChar() : "?");
					result = Dia::API::CommandRisk();
					result.risky = true;
					std::strncpy(result.description, "risk check failed", sizeof(result.description) - 1);
				}
				result.description[sizeof(result.description) - 1] = '\0';
				return result;
			}
			return result;
		}

		void EditorActionRegistry::RegisterBuiltinActions()
		{
			static const EditorActionParam kParams[] = {
				{ "action", "string", true,  "Name of the action to check" },
				{ "params", "object", false, "Params the action would be called with" },
			};

			EditorActionDescriptor d;
			d.name                = Dia::Core::StringCRC("actions.check_risk");
			d.meta.description    = "Ask whether a call to an action is risky before running it";
			d.meta.category       = "actions";
			d.meta.owner          = "EditorActionRegistry";
			d.meta.effect         = Dia::API::CommandEffect::kObserve;
			d.meta.params         = kParams;
			d.meta.paramCount     = 2;
			d.dispatchThread      = DispatchThread::kCallerThread;
			d.handler             = [this](const Json::Value& p)
			{
				Json::Value out(Json::objectValue);
				Dia::API::CommandRisk r;
				if (p.isObject() && p["action"].isString())
				{
					r = CheckActionRisk(
						Dia::Core::StringCRC(p["action"].asCString()),
						p.isMember("params") ? p["params"] : Json::Value(Json::objectValue));
				}
				else
				{
					DIA_LOG_WARNING("EditorActionRegistry", "actions.check_risk called without a string 'action' - reporting not risky");
				}
				out["risky"]       = r.risky;
				out["description"] = r.description;
				return out;
			};
			RegisterAction(d);
		}

		const EditorActionManifest& EditorActionRegistry::GetManifest() const
		{
			return mManifest;
		}

	} // namespace Editor
} // namespace Dia
