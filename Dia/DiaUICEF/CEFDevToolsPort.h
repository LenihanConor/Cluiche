////////////////////////////////////////////////////////////////////////////////
// Filename: CEFDevToolsPort.h
// Header-only, CEF-free decision for the DevTools remote debugging port.
////////////////////////////////////////////////////////////////////////////////
#pragma once

namespace Dia
{
	namespace UICEF
	{
		static const int kRemoteDebuggingPortUnset = -1;
		static const int kDefaultDebugRemoteDebuggingPort = 9222;

		// An explicitly configured port (>= 0) is honoured in every build configuration.
		// Unset (negative): 9222 in Debug builds, 0 (off) otherwise.
		inline int ResolveRemoteDebuggingPort(int configuredOrUnset, bool isDebugBuild)
		{
			if (configuredOrUnset >= 0)
				return configuredOrUnset;
			return isDebugBuild ? kDefaultDebugRemoteDebuggingPort : 0;
		}
	}
}
