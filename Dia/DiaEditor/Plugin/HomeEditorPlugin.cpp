#include "DiaEditor/Plugin/HomeEditorPlugin.h"
#include "DiaEditor/Plugin/EditorPluginRegistrationMacros.h"
#include "DiaEditor/Plugin/PluginServiceLocator.h"
#include "DiaEditor/EditorActions/EditorActionRegistryService.h"
#include "DiaEditor/EditorActions/EditorActionDescriptor.h"
#include <DiaAPI/CommandRegistry/CommandRegistry.h>

namespace Dia
{
	namespace Editor
	{
		// Registers <prefix>.get_state (read-only): the minimum the F7 smoke journey asserts.
		static void RegisterGetStateAction(PluginServiceLocator* services)
		{
			if (services == nullptr)
				return;
			EditorActionRegistryService* regSvc = services->GetService<EditorActionRegistryService>();
			if (regSvc == nullptr || regSvc->GetRegistry() == nullptr)
				return;

			EditorActionDescriptor getState;
			getState.name = Dia::Core::StringCRC("home.get_state");
			getState.meta.description = "Returns whether the Home plugin is loaded. Read-only; used by the editor smoke journey.";
			getState.meta.category = "home";
			getState.meta.owner = "HomeEditorPlugin";
			getState.meta.effect = Dia::API::CommandEffect::kObserve;
			getState.dispatchThread = DispatchThread::kCallerThread;
			getState.handler = [](const Json::Value& /*data*/) -> Json::Value
			{
				Json::Value result;
				result["loaded"] = true;
				return result;
			};
			regSvc->GetRegistry()->RegisterAction(getState);
		}

		static void DeregisterActions(PluginServiceLocator* services)
		{
			if (services == nullptr)
				return;
			EditorActionRegistryService* regSvc = services->GetService<EditorActionRegistryService>();
			if (regSvc != nullptr && regSvc->GetRegistry() != nullptr)
				regSvc->GetRegistry()->DeregisterActionsForOwner(Dia::Core::StringCRC("HomeEditorPlugin"));
		}

		void HomeEditorPlugin::OnPluginLoad()
		{
			RegisterGetStateAction(GetServices());
		}

		void HomeEditorPlugin::OnPluginUnload()
		{
			DeregisterActions(GetServices());
		}
	}
}

using namespace Dia::Editor;

REGISTER_EDITOR_PLUGIN(HomeEditorPlugin, "HomeEditorPlugin")
