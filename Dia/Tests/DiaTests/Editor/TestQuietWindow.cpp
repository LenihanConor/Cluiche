// TestQuietWindow.cpp - automated runs must not steal keyboard focus or cover the user's work.

#include <gtest/gtest.h>
#include <DiaWindow/NativeWindow.h>
#include <DiaCore/Strings/String64.h>

#include <windows.h>

namespace
{
	Dia::Window::IWindow* MakeWindow()
	{
		Dia::Window::IWindow::Settings::Dimensions dims(320u, 200u);
		Dia::Window::IWindow::Settings::Style style;
		Dia::Core::Containers::String64 title("QuietWindowTest");
		Dia::Window::IWindow::Settings settings(title, dims, style);
		return Dia::Window::CreateNativeWindow(settings);
	}

	struct QuietGuard
	{
		explicit QuietGuard(bool quiet) { Dia::Window::SetNativeWindowsQuiet(quiet); }
		~QuietGuard() { Dia::Window::SetNativeWindowsQuiet(false); }
	};
}

TEST(QuietWindow, QuietMode_WindowIsVisibleButNotForegroundOrOnTop)
{
	QuietGuard guard(true);
	HWND before = GetForegroundWindow();
	Dia::Window::IWindow* window = MakeWindow();
	ASSERT_NE(window, nullptr);

	HWND hwnd = static_cast<HWND>(window->GetSystemHandle());
	EXPECT_TRUE(IsWindowVisible(hwnd));          // Chromium only runs the page in a shown window
	EXPECT_EQ(GetForegroundWindow(), before);
	EXPECT_NE(GetTopWindow(nullptr), hwnd);

	Dia::Window::DestroyNativeWindow(window);
}

TEST(QuietWindow, ShowQuietly_ShowsWithoutTakingForeground)
{
	QuietGuard guard(true);
	HWND before = GetForegroundWindow();
	Dia::Window::IWindow* window = MakeWindow();
	ASSERT_NE(window, nullptr);

	Dia::Window::ShowNativeWindowQuietly(window);

	HWND hwnd = static_cast<HWND>(window->GetSystemHandle());
	EXPECT_TRUE(IsWindowVisible(hwnd));
	EXPECT_NE(GetForegroundWindow(), hwnd);
	EXPECT_EQ(GetForegroundWindow(), before);
	// Not on top of the z-order, so it can't cover the user's work.
	EXPECT_NE(GetTopWindow(nullptr), hwnd);

	Dia::Window::DestroyNativeWindow(window);
}

TEST(QuietWindow, DefaultMode_WindowIsShownOnCreation)
{
	QuietGuard guard(false);
	Dia::Window::IWindow* window = MakeWindow();
	ASSERT_NE(window, nullptr);

	EXPECT_TRUE(IsWindowVisible(static_cast<HWND>(window->GetSystemHandle())));

	Dia::Window::DestroyNativeWindow(window);
}
