#include "DiaEditor/Plugin/PluginBrowserEditorPlugin.h"
#include "DiaEditor/Plugin/EditorPluginRegistrationMacros.h"
#include "DiaEditor/Plugin/EditorPluginRegistry.h"
#include "DiaEditor/Plugin/IPluginLoader.h"
#include "DiaEditor/Plugin/EditorPluginBase.h"
#include "DiaEditor/Plugin/PluginServiceLocator.h"
#include "DiaEditor/EditorActions/EditorActionRegistryService.h"
#include "DiaEditor/EditorActions/EditorActionDescriptor.h"

#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaObservation/Log/DiaLog.h>
#include <algorithm>
#include <string>

namespace Dia
{
	namespace Editor
	{
		void PluginBrowserEditorPlugin::OnPluginLoad()
		{
			DIA_LOG_INFO("Editor", "PluginBrowserEditorPlugin: OnPluginLoad");

			RegisterHandler(Dia::Core::StringCRC("plugin_browser.get_available"),
				[this](const Json::Value& /*data*/) -> Json::Value
				{
					return BuildAvailableList();
				});

			RegisterHandler(Dia::Core::StringCRC("plugin_browser.load"),
				[this](const Json::Value& data) -> Json::Value
				{
					return HandleLoad(data, "_browser");
				});

			RegisterHandler(Dia::Core::StringCRC("plugin_browser.unload"),
				[this](const Json::Value& data) -> Json::Value
				{
					const char* typeIdStr = data.isMember("typeId") ? data["typeId"].asCString() : nullptr;
					if (typeIdStr == nullptr || typeIdStr[0] == '\0')
						return MakeErrorResponse("typeId is required");

					Dia::Core::StringCRC typeId(typeIdStr);

					if (GetPluginLoader() == nullptr)
						return MakeErrorResponse("plugin loader not available");

					if (!GetPluginLoader()->IsPluginTypeLoaded(typeId))
						return MakeErrorResponse("plugin is not loaded");

					if (GetPluginLoader()->IsPluginPinned(typeId))
						return MakeErrorResponse("plugin is pinned and cannot be unloaded");

					bool success = GetPluginLoader()->UnloadPlugin(typeId);
					if (!success)
						return MakeErrorResponse("failed to unload plugin");

					return MakeSuccessResponse();
				});

			DIA_LOG_INFO("Editor", "PluginBrowserEditorPlugin: Registered request handlers");

			// Dual-register the generic load/unload actions in EditorActionRegistry so they
			// appear in the manifest and can be called via Python / DiaAPI without going through
			// the WebUIBridge. The handlers are identical to the WebUIBridge path above.
			if (GetServices() != nullptr)
			{
				Dia::Editor::EditorActionRegistryService* regSvc =
					GetServices()->GetService<Dia::Editor::EditorActionRegistryService>();
				if (regSvc != nullptr && regSvc->GetRegistry() != nullptr)
				{
					Dia::Editor::EditorActionRegistry* api = regSvc->GetRegistry();

					Dia::Editor::EditorActionDescriptor load;
					load.name           = Dia::Core::StringCRC("plugin_browser.load");
					load.meta.description    = "Loads a plugin by type ID, creating a new instance in the editor. Returns an error if the plugin is already loaded, if the type ID is not registered, if the plugin is game-scoped and its game is not loaded, or if no plugin loader is available. Use get_available to enumerate valid typeId values.";
					load.meta.category       = "plugin_browser";
					load.meta.owner          = "PluginBrowserEditorPlugin";
					load.meta.effect = Dia::API::CommandEffect::kControl;
					load.dispatchThread = Dia::Editor::DispatchThread::kMainThread;
					Dia::Editor::EditorActionParam typeIdParam;
					typeIdParam.name        = "typeId";
					typeIdParam.type        = "string";
					typeIdParam.required    = true;
					typeIdParam.description = "Plugin type ID as returned by get_available, e.g. 'DiaSceneEditorPlugin'.";
					load.meta.params     = &typeIdParam;
					load.meta.paramCount = 1;
					load.handler        = [this](const Json::Value& data) -> Json::Value {
						DIA_LOG_INFO("Editor", "PluginBrowserEditorPlugin: loading plugin via action");
						return HandleLoad(data, "_action");
					};
					api->RegisterAction(load);

					Dia::Editor::EditorActionDescriptor unload;
					unload.name           = Dia::Core::StringCRC("plugin_browser.unload");
					unload.meta.description    = "Unloads a currently-loaded plugin by type ID. Returns an error if the plugin is not loaded, if it is pinned (built-in plugins cannot be unloaded), or if unload fails. Use get_available to check loaded and pinned flags before calling.";
					unload.meta.category       = "plugin_browser";
					unload.meta.owner          = "PluginBrowserEditorPlugin";
					unload.meta.effect = Dia::API::CommandEffect::kControl;
					unload.dispatchThread = Dia::Editor::DispatchThread::kMainThread;
					Dia::Editor::EditorActionParam unloadTypeIdParam;
					unloadTypeIdParam.name        = "typeId";
					unloadTypeIdParam.type        = "string";
					unloadTypeIdParam.required    = true;
					unloadTypeIdParam.description = "Plugin type ID to unload.";
					unload.meta.params     = &unloadTypeIdParam;
					unload.meta.paramCount = 1;
					unload.handler        = [this](const Json::Value& data) -> Json::Value {
						const char* typeIdStr = data.isMember("typeId") ? data["typeId"].asCString() : nullptr;
						if (typeIdStr == nullptr || typeIdStr[0] == '\0')
							return MakeErrorResponse("typeId is required");
						Dia::Core::StringCRC typeId(typeIdStr);
						if (GetPluginLoader() == nullptr) return MakeErrorResponse("plugin loader not available");
						if (!GetPluginLoader()->IsPluginTypeLoaded(typeId)) return MakeErrorResponse("plugin is not loaded");
						if (GetPluginLoader()->IsPluginPinned(typeId)) return MakeErrorResponse("plugin is pinned and cannot be unloaded");
						DIA_LOG_INFO("Editor", "PluginBrowserEditorPlugin: unloading plugin via action");
						bool success = GetPluginLoader()->UnloadPlugin(typeId);
						if (!success) return MakeErrorResponse("failed to unload plugin");
						return MakeSuccessResponse();
					};
					api->RegisterAction(unload);

					Dia::Editor::EditorActionDescriptor getAvailable;
					getAvailable.name           = Dia::Core::StringCRC("plugin_browser.get_available");
					getAvailable.meta.description    = "Returns the list of all registered editor plugin types with their current load state. Each entry includes the plugin's name, version, description, type ID, whether it is currently loaded, and whether it is pinned (pinned plugins cannot be unloaded). Game-scoped plugins whose game is not loaded are omitted. Call this to discover valid typeId values for plugin_browser.load and plugin_browser.unload.";
					getAvailable.meta.category       = "plugin_browser";
					getAvailable.meta.owner          = "PluginBrowserEditorPlugin";
					getAvailable.meta.effect = Dia::API::CommandEffect::kObserve;
					getAvailable.dispatchThread = Dia::Editor::DispatchThread::kCallerThread;
					getAvailable.handler        = [this](const Json::Value& /*data*/) -> Json::Value
					{
						return BuildAvailableList();
					};
					api->RegisterAction(getAvailable);

					DIA_LOG_INFO("Editor", "PluginBrowserEditorPlugin: Dual-registered load/unload/get_available actions in EditorActionRegistry");
				}
			}

			EditorPluginRegistry& registry = EditorPluginRegistry::Instance();
			for (unsigned int i = 0; i < registry.GetRegisteredCount(); ++i)
			{
				const Dia::Core::StringCRC typeId = registry.GetRegisteredTypeId(i);
				if (!registry.IsOutOfGameScope(typeId))
					RegisterPaletteCommands(typeId);
			}
			DIA_LOG_INFO("Editor", "PluginBrowserEditorPlugin: Registered %u plugin load/unload command pairs", mPaletteTypes.Size());

			registry.AddGameScopeListener(&PluginBrowserEditorPlugin::OnGameScopeChanged, this);
			mGameScopeListenerAdded = true;
		}

		void PluginBrowserEditorPlugin::OnPluginUnload()
		{
			if (mGameScopeListenerAdded)
			{
				EditorPluginRegistry::Instance().RemoveGameScopeListener(&PluginBrowserEditorPlugin::OnGameScopeChanged, this);
				mGameScopeListenerAdded = false;
			}

			while (mPaletteTypes.Size() > 0)
				UnregisterPaletteCommands(mPaletteTypes[mPaletteTypes.Size() - 1]);

			if (GetServices() != nullptr)
			{
				Dia::Editor::EditorActionRegistryService* regSvc =
					GetServices()->GetService<Dia::Editor::EditorActionRegistryService>();
				if (regSvc != nullptr && regSvc->GetRegistry() != nullptr)
				{
					regSvc->GetRegistry()->DeregisterActionsForOwner(
						Dia::Core::StringCRC("PluginBrowserEditorPlugin"));
				}
			}
			DIA_LOG_INFO("Editor", "PluginBrowserEditorPlugin: OnPluginUnload");
		}

		void PluginBrowserEditorPlugin::OnUpdate(float deltaTime)
		{
			EditorPluginBase::OnUpdate(deltaTime);
			if (mPaletteSyncPending && !Dia::API::IsInsideCommandCallback())
			{
				mPaletteSyncPending = false;
				SyncPaletteCommandsToScope();
			}
		}

		Json::Value PluginBrowserEditorPlugin::BuildAvailableList() const
		{
			Json::Value result;
			result["plugins"] = Json::arrayValue;

			EditorPluginRegistry& registry = EditorPluginRegistry::Instance();
			for (unsigned int i = 0; i < registry.GetRegisteredCount(); ++i)
			{
				const Dia::Core::StringCRC& typeId = registry.GetRegisteredTypeId(i);
				// Out-of-scope game plugins are omitted entirely; the .cluicheproj filter stays display-only.
				if (registry.IsOutOfGameScope(typeId))
					continue;
				if (!registry.IsInScopeFilter(typeId))
					continue;
				EditorPluginInfo info = registry.GetFactory(i)->GetPluginInfo();

				Json::Value entry;
				entry["name"] = info.name;
				entry["version"] = info.version;
				entry["description"] = info.description;
				entry["typeId"] = typeId.AsChar();
				entry["loaded"] = (GetPluginLoader() != nullptr) ? GetPluginLoader()->IsPluginTypeLoaded(typeId) : false;
				entry["pinned"] = (GetPluginLoader() != nullptr) ? GetPluginLoader()->IsPluginPinned(typeId) : false;

				result["plugins"].append(entry);
			}

			return result;
		}

		Json::Value PluginBrowserEditorPlugin::HandleLoad(const Json::Value& data, const char* instanceSuffix)
		{
			const char* typeIdStr = data.isMember("typeId") ? data["typeId"].asCString() : nullptr;
			if (typeIdStr == nullptr || typeIdStr[0] == '\0')
				return MakeErrorResponse("typeId is required");

			Dia::Core::StringCRC typeId(typeIdStr);

			if (GetPluginLoader() == nullptr)
				return MakeErrorResponse("plugin loader not available");

			if (GetPluginLoader()->IsPluginTypeLoaded(typeId))
				return MakeErrorResponse("plugin is already loaded");

			if (!EditorPluginRegistry::Instance().IsPluginRegistered(typeId))
				return MakeErrorResponse("plugin type not registered");

			if (EditorPluginRegistry::Instance().IsOutOfGameScope(typeId))
				return MakeErrorResponse("plugin is not available in the current game");

			Dia::Core::StringCRC instanceId((std::string(typeIdStr) + instanceSuffix).c_str());
			GetPluginLoader()->LoadPlugin(typeId, instanceId);

			if (!GetPluginLoader()->IsPluginTypeLoaded(typeId))
				return MakeErrorResponse("plugin load refused (capacity or load error)");

			return MakeSuccessResponse();
		}

		bool PluginBrowserEditorPlugin::HasPaletteCommands(const Dia::Core::StringCRC& typeId) const
		{
			for (unsigned int i = 0; i < mPaletteTypes.Size(); ++i)
			{
				if (mPaletteTypes[i] == typeId)
					return true;
			}
			return false;
		}

		void PluginBrowserEditorPlugin::RegisterPaletteCommands(const Dia::Core::StringCRC& typeId)
		{
			if (HasPaletteCommands(typeId) || mPaletteTypes.IsFull())
				return;

			IPluginLoader* loader = GetPluginLoader();

			std::string typeIdLower(typeId.AsChar());
			std::transform(typeIdLower.begin(), typeIdLower.end(), typeIdLower.begin(), ::tolower);

			{
				std::string loadName = std::string("plugin.load.") + typeIdLower;
				Dia::API::CommandInfoJson loadCmd;
				loadCmd.name = Dia::Core::StringCRC(loadName.c_str());
				loadCmd.meta.description = "Load plugin";
				loadCmd.meta.category = "plugin";
				loadCmd.meta.owner = "PluginBrowser";
				loadCmd.meta.effect = Dia::API::CommandEffect::kControl;
				loadCmd.callback = [loader, typeId](const Json::Value&) -> Json::Value {
					if (loader != nullptr)
					{
						std::string instanceId = std::string(typeId.AsChar()) + "_palette";
						loader->LoadPlugin(typeId, Dia::Core::StringCRC(instanceId.c_str()));
					}
					return Json::Value(Json::objectValue);
				};
				Dia::API::RegisterCommandJson(loadCmd);
			}

			{
				std::string unloadName = std::string("plugin.unload.") + typeIdLower;
				Dia::API::CommandInfoJson unloadCmd;
				unloadCmd.name = Dia::Core::StringCRC(unloadName.c_str());
				unloadCmd.meta.description = "Unload plugin";
				unloadCmd.meta.category = "plugin";
				unloadCmd.meta.owner = "PluginBrowser";
				unloadCmd.meta.effect = Dia::API::CommandEffect::kDestructive;
				unloadCmd.callback = [loader, typeId](const Json::Value&) -> Json::Value {
					if (loader != nullptr)
					{
						loader->UnloadPlugin(typeId);
					}
					return Json::Value(Json::objectValue);
				};
				Dia::API::RegisterCommandJson(unloadCmd);
			}

			mPaletteTypes.Add(typeId);
		}

		void PluginBrowserEditorPlugin::UnregisterPaletteCommands(const Dia::Core::StringCRC& typeId)
		{
			for (unsigned int i = 0; i < mPaletteTypes.Size(); ++i)
			{
				if (mPaletteTypes[i] == typeId)
				{
					std::string typeIdLower(typeId.AsChar());
					std::transform(typeIdLower.begin(), typeIdLower.end(), typeIdLower.begin(), ::tolower);
					Dia::API::UnregisterCommandJson(Dia::Core::StringCRC((std::string("plugin.load.") + typeIdLower).c_str()));
					Dia::API::UnregisterCommandJson(Dia::Core::StringCRC((std::string("plugin.unload.") + typeIdLower).c_str()));
					mPaletteTypes.RemoveAt(i);
					return;
				}
			}
		}

		void PluginBrowserEditorPlugin::SyncPaletteCommandsToScope()
		{
			EditorPluginRegistry& registry = EditorPluginRegistry::Instance();
			for (unsigned int i = 0; i < registry.GetRegisteredCount(); ++i)
			{
				const Dia::Core::StringCRC typeId = registry.GetRegisteredTypeId(i);
				if (!registry.IsGameScoped(typeId))
					continue;
				if (registry.IsOutOfGameScope(typeId))
					UnregisterPaletteCommands(typeId);
				else
					RegisterPaletteCommands(typeId);
			}
		}

		void PluginBrowserEditorPlugin::NotifyBrowserChanged()
		{
			// The Plugin Browser UI listens for this topic and re-queries plugin_browser.get_available.
			if (GetBridge() != nullptr)
				GetBridge()->NotifyUIDataChanged("plugin_browser_changed", Json::Value(Json::objectValue));
		}

		void PluginBrowserEditorPlugin::OnGameScopeChanged(void* userData, const Dia::Core::StringCRC& /*oldGame*/, const Dia::Core::StringCRC& /*newGame*/)
		{
			PluginBrowserEditorPlugin* self = static_cast<PluginBrowserEditorPlugin*>(userData);
			// DiaAPI rejects registry mutation inside a command callback (e.g. a game loaded from a palette
			// command), so defer the palette sync to the next OnUpdate in that case.
			if (Dia::API::IsInsideCommandCallback())
				self->mPaletteSyncPending = true;
			else
				self->SyncPaletteCommandsToScope();
			self->NotifyBrowserChanged();
		}
	}
}

using namespace Dia::Editor;

REGISTER_EDITOR_PLUGIN(PluginBrowserEditorPlugin, "PluginBrowserEditorPlugin")
