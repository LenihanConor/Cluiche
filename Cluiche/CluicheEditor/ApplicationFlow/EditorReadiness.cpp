#include "EditorReadiness.h"

#include <DiaCore/Json/external/json/json.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <fstream>

namespace Cluiche
{
	namespace Editor
	{
		namespace
		{
			std::string Compact(const Json::Value& v)
			{
				Json::StreamWriterBuilder b;
				b["indentation"] = "";
				return Json::writeString(b, v);
			}
		}

		std::string BuildReadyLine(const ReadinessInfo& info)
		{
			Json::Value v(Json::objectValue);
			v["app"]           = info.app ? info.app : "";
			v["pid"]           = static_cast<Json::UInt>(info.pid);
			v["gateway_port"]  = static_cast<int>(info.gatewayPort);
			v["devtools_port"] = static_cast<int>(info.devtoolsPort);
			v["session"]       = info.session ? info.session : "";
			return "DIA_READY " + Compact(v);
		}

		std::string BuildFailedLine(const char* app, const char* reason)
		{
			Json::Value v(Json::objectValue);
			v["app"]    = app ? app : "";
			v["reason"] = reason ? reason : "";
			return "DIA_FAILED " + Compact(v);
		}

		bool StdoutReadinessSink::WriteLine(const std::string& line)
		{
			// The editor is a Windows-subsystem exe: the CRT's stdout is not wired to an inherited pipe or file, so
			// printf output is lost. Write straight to the process's standard output handle instead.
			const HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
			// No usable standard output (GUI-subsystem exe started without redirected handles) means there is no
			// stdout sink to write to; that is not a failure. The --ready-file sink is the reliable channel.
			if (h == nullptr || h == INVALID_HANDLE_VALUE || GetFileType(h) == FILE_TYPE_UNKNOWN)
				return true;
			const std::string text = line + "\n";
			DWORD written = 0;
			if (!WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &written, nullptr))
				return false;
			FlushFileBuffers(h);   // fails harmlessly on consoles and some pipes; the bytes are already written
			return written == text.size();
		}

		bool FileReadinessSink::WriteLine(const std::string& line)
		{
			std::ofstream out(mPath, std::ios::binary | std::ios::trunc);
			if (!out.is_open())
				return false;
			out << line << '\n';
			out.flush();
			return out.good();
		}

		void ReadinessReporter::AddSink(IReadinessSink* sink)
		{
			if (sink != nullptr)
				mSinks.push_back(sink);
		}

		void ReadinessReporter::SetInfo(const ReadinessInfo& info)
		{
			mInfo = info;
			// Keep our own copy of the strings so the caller's buffers can go away.
			mApp     = info.app ? info.app : "";
			mSession = info.session ? info.session : "";
			mInfo.app     = mApp.c_str();
			mInfo.session = mSession.c_str();
		}

		void ReadinessReporter::Emit(const std::string& line)
		{
			mDone = true;
			for (IReadinessSink* sink : mSinks)
			{
				if (!sink->WriteLine(line))
					++mFailedSinkWrites;
			}
		}

		bool ReadinessReporter::Update(bool gatewayListening, bool shellReady)
		{
			if (!mEnabled || mDone || !gatewayListening || !shellReady)
				return false;
			ReadinessInfo info = mInfo;
			info.app = mApp.c_str();
			info.session = mSession.c_str();
			Emit(BuildReadyLine(info));
			return true;
		}

		bool ReadinessReporter::Fail(const char* reason)
		{
			if (!mEnabled || mDone)
				return false;
			mFailed = true;
			Emit(BuildFailedLine(mApp.c_str(), reason));
			return true;
		}
	}
}
