////////////////////////////////////////////////////////////////////////////////
// Filename: NativeWindow.cpp
////////////////////////////////////////////////////////////////////////////////
#include "NativeWindow.h"
#include "Win32Window.h"

#include <windows.h>

namespace Dia
{
	namespace Window
	{
		namespace
		{
			bool sQuiet = false;
		}

		void SetNativeWindowsQuiet(bool quiet) { sQuiet = quiet; }
		bool AreNativeWindowsQuiet() { return sQuiet; }

		void ShowNativeWindowQuietly(IWindow* window)
		{
			if (window == nullptr)
				return;
			HWND hwnd = static_cast<HWND>(window->GetSystemHandle());
			if (hwnd == nullptr)
				return;
			ShowWindow(hwnd, SW_SHOWNOACTIVATE);
			SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		}

		IWindow* CreateNativeWindow(const IWindow::Settings& settings,
			WindowCloseCallback onClose)
		{
			Win32Window* window = new Win32Window();
			if (onClose)
				window->SetCloseCallback(onClose);
			window->Initialize(settings);
			return window;
		}

		void SetNativeResizeCallback(IWindow* window, WindowResizeCallback onResize)
		{
			if (Win32Window* w = static_cast<Win32Window*>(window))
				w->SetResizeCallback(onResize);
		}

		void SetNativeMoveResizeCallback(IWindow* window, WindowMoveResizeCallback onMoveResize)
		{
			if (Win32Window* w = static_cast<Win32Window*>(window))
				w->SetMoveResizeCallback(onMoveResize);
		}

		void DestroyNativeWindow(IWindow* window)
		{
			delete window;
		}

		void PumpNativeMessages(IWindow* window)
		{
			if (Win32Window* w = static_cast<Win32Window*>(window))
				w->PumpMessages();
		}
	}
}
