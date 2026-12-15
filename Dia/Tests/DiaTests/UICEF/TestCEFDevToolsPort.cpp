////////////////////////////////////////////////////////////////////////////////
// Tests for CEF DevTools port resolution
////////////////////////////////////////////////////////////////////////////////
#include <gtest/gtest.h>
#include <DiaUICEF/CEFDevToolsPort.h>

using namespace Dia::UICEF;

TEST(CEFDevToolsPort, ExplicitPort_HonouredInDebug)
{
	EXPECT_EQ(9333, ResolveRemoteDebuggingPort(9333, true));
}

TEST(CEFDevToolsPort, ExplicitPort_HonouredInRelease)
{
	EXPECT_EQ(9333, ResolveRemoteDebuggingPort(9333, false));
}

TEST(CEFDevToolsPort, Unset_DefaultsTo9222InDebug)
{
	EXPECT_EQ(9222, ResolveRemoteDebuggingPort(kRemoteDebuggingPortUnset, true));
}

TEST(CEFDevToolsPort, Unset_OffInRelease)
{
	EXPECT_EQ(0, ResolveRemoteDebuggingPort(kRemoteDebuggingPortUnset, false));
}

TEST(CEFDevToolsPort, ExplicitZero_DisablesEvenInDebug)
{
	EXPECT_EQ(0, ResolveRemoteDebuggingPort(0, true));
}
