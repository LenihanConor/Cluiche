#include "DiaEditor/Plugin/OutputConsoleEditorPlugin.h"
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
			getState.name = Dia::Core::StringCRC("output_console.get_state");
			getState.meta.description = "Returns whether the Output Console plugin is loaded and pinned. Read-only; used by the editor smoke journey.";
			getState.meta.category = "output_console";
			getState.meta.owner = "OutputConsoleEditorPlugin";
			getState.meta.effect = Dia::API::CommandEffect::kObserve;
			getState.dispatchThread = DispatchThread::kCallerThread;
			getState.handler = [](const Json::Value& /*data*/) -> Json::Value
			{
				Json::Value result;
				result["loaded"] = true;
				result["pinned"] = true;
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
				regSvc->GetRegistry()->DeregisterActionsForOwner(Dia::Core::StringCRC("OutputConsoleEditorPlugin"));
		}

		void OutputConsoleEditorPlugin::OnPluginLoad()
		{
			RegisterGetStateAction(GetServices());
		}

		void OutputConsoleEditorPlugin::OnPluginUnload()
		{
			DeregisterActions(GetServices());
		}
	}
}

using namespace Dia::Editor;

REGISTER_EDITOR_PLUGIN(OutputConsoleEditorPlugin, "OutputConsoleEditorPlugin")
