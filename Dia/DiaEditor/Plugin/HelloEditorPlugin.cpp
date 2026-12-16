#include "DiaEditor/Plugin/HelloEditorPlugin.h"
#include "DiaEditor/Plugin/EditorPluginRegistrationMacros.h"

#include "DiaEditor/Plugin/PluginServiceLocator.h"
#include "DiaEditor/EditorActions/EditorActionRegistryService.h"
#include "DiaEditor/EditorActions/EditorActionDescriptor.h"
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaObservation/Log/DiaLog.h>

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
			getState.name = Dia::Core::StringCRC("hello.get_state");
			getState.meta.description = "Returns whether the Hello plugin is loaded. Read-only; used by the editor smoke journey.";
			getState.meta.category = "hello";
			getState.meta.owner = "HelloEditorPlugin";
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
				regSvc->GetRegistry()->DeregisterActionsForOwner(Dia::Core::StringCRC("HelloEditorPlugin"));
		}

		HelloEditorPlugin::HelloEditorPlugin()
			: mLoaded(false)
		{}

		void HelloEditorPlugin::OnLoad(const EditorPluginContext& context)
		{
			mLoaded = true;
			mServices = context.mServices;
			RegisterGetStateAction(mServices);
			DIA_LOG_INFO("Editor", "HelloEditorPlugin: OnLoad");
		}

		void HelloEditorPlugin::OnUnload()
		{
			mLoaded = false;
			DeregisterActions(mServices);
			mServices = nullptr;
			DIA_LOG_INFO("Editor", "HelloEditorPlugin: OnUnload");
		}

		void HelloEditorPlugin::OnUpdate(float /*deltaTime*/)
		{
		}
	}
}

using namespace Dia::Editor;

REGISTER_EDITOR_PLUGIN(HelloEditorPlugin, "HelloEditorPlugin")
