#include "EditorLaunchOptions.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstring>
#include <vector>

namespace Cluiche
{
	namespace Editor
	{
		namespace
		{
			// Digits only, 1..65535.
			bool ParsePort(const char* text, uint16_t& out)
			{
				if (text == nullptr || text[0] == '\0')
					return false;
				uint32_t value = 0;
				for (const char* p = text; *p != '\0'; ++p)
				{
					if (*p < '0' || *p > '9')
						return false;
					value = value * 10u + static_cast<uint32_t>(*p - '0');
					if (value > 65535u)
						return false;
				}
				if (value == 0u)
					return false;
				out = static_cast<uint16_t>(value);
				return true;
			}

			bool StartsWith(const char* text, const char* prefix, size_t prefixLen)
			{
				return std::strncmp(text, prefix, prefixLen) == 0;
			}

			std::string ToUtf8(const wchar_t* wide)
			{
				const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
				if (bytes <= 1)
					return std::string();
				std::string out(static_cast<size_t>(bytes), '\0');
				WideCharToMultiByte(CP_UTF8, 0, wide, -1, &out[0], bytes, nullptr, nullptr);
				out.resize(static_cast<size_t>(bytes - 1));
				return out;
			}
		}

		EditorLaunchOptions EditorLaunchOptions::Parse(int argc, const char* const* argv)
		{
			EditorLaunchOptions out;
			if (argv == nullptr)
				return out;

			static const char kGateway[]  = "--gateway-port=";
			static const char kDevtools[] = "--devtools-port=";
			static const char kCache[]    = "--cef-cache=";
			static const char kProject[]  = "--project=";
			static const char kReady[]    = "--ready-file=";

			for (int i = 1; i < argc; ++i)
			{
				const char* arg = argv[i];
				if (arg == nullptr)
					continue;

				if (std::strcmp(arg, "--automation") == 0)
				{
					out.mAutomation = true;
				}
				else if (StartsWith(arg, kGateway, sizeof(kGateway) - 1))
				{
					uint16_t port = 0;
					if (ParsePort(arg + sizeof(kGateway) - 1, port))
					{
						out.mGatewayPort        = port;
						out.mGatewayPortInvalid = false;
						out.mGatewayPortGiven   = true;
					}
					else
					{
						out.mGatewayPort        = kDefaultGatewayPort;
						out.mGatewayPortInvalid = true;
						out.mGatewayPortGiven   = false;
					}
				}
				else if (StartsWith(arg, kDevtools, sizeof(kDevtools) - 1))
				{
					uint16_t port = 0;
					if (ParsePort(arg + sizeof(kDevtools) - 1, port))
					{
						out.mDevtoolsPort        = port;
						out.mDevtoolsPortInvalid = false;
					}
					else
					{
						out.mDevtoolsPort        = kDefaultDevtoolsPort;
						out.mDevtoolsPortInvalid = true;
					}
				}
				else if (StartsWith(arg, kCache, sizeof(kCache) - 1))
				{
					out.mCefCache = arg + sizeof(kCache) - 1;
				}
				else if (StartsWith(arg, kReady, sizeof(kReady) - 1))
				{
					out.mReadyFile = arg + sizeof(kReady) - 1;
				}
				else if (StartsWith(arg, kProject, sizeof(kProject) - 1))
				{
					out.mDiagamePath = arg + sizeof(kProject) - 1;
				}
				else if (arg[0] != '-' && arg[0] != '\0' && out.mProjectPath.empty())
				{
					// First non-flag argument is the .cluicheproj path.
					out.mProjectPath = arg;
				}
			}
			return out;
		}

		EditorLaunchOptions EditorLaunchOptions::ParseCommandLineW(const wchar_t* commandLine)
		{
			if (commandLine == nullptr || commandLine[0] == L'\0')
				return EditorLaunchOptions();

			const wchar_t* p = commandLine;
			std::vector<std::string> args;
			args.push_back(std::string());   // argv[0] placeholder; the exe token is skipped below

			// Skip exe argv[0].
			if (*p == L'"')
			{
				++p;
				while (*p && *p != L'"') ++p;
				if (*p == L'"') ++p;
			}
			else
			{
				while (*p && *p != L' ' && *p != L'\t') ++p;
			}

			while (*p != L'\0')
			{
				while (*p == L' ' || *p == L'\t') ++p;
				if (*p == L'\0') break;

				wchar_t arg[512] = {0};
				wchar_t* dest = arg;
				wchar_t* end  = arg + (sizeof(arg) / sizeof(arg[0])) - 1;

				if (*p == L'"')
				{
					++p;
					while (*p && *p != L'"' && dest < end) *dest++ = *p++;
					if (*p == L'"') ++p;
				}
				else
				{
					while (*p && *p != L' ' && *p != L'\t' && dest < end) *dest++ = *p++;
				}
				*dest = L'\0';
				args.push_back(ToUtf8(arg));
			}

			std::vector<const char*> argv;
			argv.reserve(args.size());
			for (const std::string& a : args)
				argv.push_back(a.c_str());
			return Parse(static_cast<int>(argv.size()), argv.data());
		}

		const EditorLaunchOptions& EditorLaunchOptions::Get()
		{
			// Function-local immutable value: parsed once from the process command line.
			static const EditorLaunchOptions sOptions = ParseCommandLineW(GetCommandLineW());
			return sOptions;
		}
	}
}
