////////////////////////////////////////////////////////////////////////////////
// Filename: NativeWindow.h
// Platform-neutral factory for the host OS window. Callers receive an IWindow*
// and never need to know about Win32Window, HWND, or <windows.h>.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaWindow/Interface/IWindow.h>

#include <functional>

namespace Dia
{
	namespace Window
	{
		using WindowCloseCallback = std::function<void()>;
		using WindowResizeCallback = std::function<void(int, int)>;
		using WindowMoveResizeCallback = std::function<void()>;

		IWindow* CreateNativeWindow(const IWindow::Settings& settings,
			WindowCloseCallback onClose = WindowCloseCallback());

		void SetNativeResizeCallback(IWindow* window, WindowResizeCallback onResize);
		void SetNativeMoveResizeCallback(IWindow* window, WindowMoveResizeCallback onMoveResize);

		void DestroyNativeWindow(IWindow* window);

		// Quiet mode (automated runs): windows created afterwards are shown without taking focus,
		// and ShowNativeWindowQuietly shows without taking focus and puts the window at the bottom of
		// the z-order, so a test run never steals the user's keyboard focus or covers their work.
		void SetNativeWindowsQuiet(bool quiet);
		bool AreNativeWindowsQuiet();
		void ShowNativeWindowQuietly(IWindow* window);

		// Drain any pending OS events for the given window.
		void PumpNativeMessages(IWindow* window);
	}
}
