#pragma once

#include <cstdint>
#include <string>

namespace Cluiche
{
	namespace Editor
	{
		// The one command-line parser for CluicheEditor.
		//
		//   --automation            gateway/automation on (default off)
		//   --gateway-port=<n>      1..65535, default 9003   (only honoured with --automation)
		//   --devtools-port=<n>     1..65535, default 9222   (only honoured with --automation)
		//   --cef-cache=<dir>       CEF cache dir, default "" = today's .cef_cache (only honoured with --automation)
		//   --ready-file=<path>     also write the DIA_READY / DIA_FAILED line to this file (only honoured with --automation)
//   --project=<path>        .diagame
		//   <first bare argument>   .cluicheproj
		//
		// An invalid port is flagged (*PortInvalid) and the default kept. Unknown arguments are ignored.
		class EditorLaunchOptions
		{
		public:
			static const uint16_t kDefaultGatewayPort  = 9003;
			static const uint16_t kDefaultDevtoolsPort = 9222;

			// Pure: parses argv[1..argc-1] (argv[0] is the exe and is skipped).
			static EditorLaunchOptions Parse(int argc, const char* const* argv);

			// Parses a full Windows command line (argv[0] included); same tokenising rules the editor always used
			// (double quotes group, no escapes, each argument capped at 511 characters).
			static EditorLaunchOptions ParseCommandLineW(const wchar_t* commandLine);

			// Parsed once from GetCommandLineW() on first use; immutable afterwards.
			static const EditorLaunchOptions& Get();

			bool               Automation()          const { return mAutomation; }
			bool               GatewayPortInvalid()  const { return mGatewayPortInvalid; }
			bool               GatewayPortGiven()    const { return mGatewayPortGiven; }   // present and valid
			bool               DevtoolsPortInvalid() const { return mDevtoolsPortInvalid; }
			const std::string& ProjectPath()         const { return mProjectPath; }   // bare argument (.cluicheproj)
			const std::string& DiagamePath()         const { return mDiagamePath; }   // --project= (.diagame)

			// Raw parsed values (defaults when absent or invalid), regardless of --automation.
			uint16_t           GatewayPort()         const { return mGatewayPort; }
			uint16_t           DevtoolsPort()        const { return mDevtoolsPort; }
			const std::string& CefCache()            const { return mCefCache; }

			// Values to act on: defaults / "no override" unless --automation is present.
			uint16_t           EffectiveGatewayPort()  const { return mAutomation ? mGatewayPort  : kDefaultGatewayPort; }
			uint16_t           EffectiveDevtoolsPort() const { return mAutomation ? mDevtoolsPort : kDefaultDevtoolsPort; }
			std::string        EffectiveCefCache()     const { return mAutomation ? mCefCache : std::string(); }
			const std::string& ReadyFile()             const { return mReadyFile; }
			std::string        EffectiveReadyFile()    const { return mAutomation ? mReadyFile : std::string(); }

		private:
			bool        mAutomation          = false;
			bool        mGatewayPortInvalid  = false;
			bool        mGatewayPortGiven    = false;
			bool        mDevtoolsPortInvalid = false;
			uint16_t    mGatewayPort         = kDefaultGatewayPort;
			uint16_t    mDevtoolsPort        = kDefaultDevtoolsPort;
			std::string mCefCache;
			std::string mReadyFile;
			std::string mProjectPath;
			std::string mDiagamePath;
		};
	}
}
