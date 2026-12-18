////////////////////////////////////////////////////////////////////////////////
// Filename: EditorUISystemFactory.cpp
////////////////////////////////////////////////////////////////////////////////
#include "EditorUISystemFactory.h"
#include "CEFUISystem.h"

namespace Dia
{
	namespace UICEF
	{
		UI::IUISystem* CreateEditorUISystem(const Window::IWindow* window,
			const EditorUISystemConfig& config)
		{
			CEFUISystem* system = new CEFUISystem(window);
			system->SetSubprocessPath(config.subprocessPath);
			system->SetAssetBasePath(config.assetBasePath);
			system->SetWindowedRendering(config.windowedRendering);
			if (config.remoteDebuggingPort >= 0)
				system->SetRemoteDebuggingPort(config.remoteDebuggingPort);
			if (config.cachePath && config.cachePath[0] != '\0')
				system->SetCachePath(config.cachePath);
			system->Initialize();
			return system;
		}

		void DestroyEditorUISystem(UI::IUISystem* system)
		{
			if (system)
			{
				system->Shutdown();
				delete system;
			}
		}
	}
}
