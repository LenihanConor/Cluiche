#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Cluiche
{
	namespace Editor
	{
		// Readiness line for automation runs (automation-launch.md). One protocol line, printed once:
		//   DIA_READY {"app":"CluicheEditor","pid":1234,"gateway_port":9003,"devtools_port":9222,"session":"..."}
		//   DIA_FAILED {"app":"CluicheEditor","reason":"..."}
		// The line goes to every registered sink (stdout by default, a file with --ready-file). Details of how
		// start-up went go to the session log, not through here.

		struct ReadinessInfo
		{
			const char* app          = "CluicheEditor";
			uint32_t    pid          = 0;
			uint16_t    gatewayPort  = 0;
			uint16_t    devtoolsPort = 0;
			const char* session      = "";
		};

		// Pure builders: single-line, prefix + space + compact JSON (no trailing newline).
		std::string BuildReadyLine(const ReadinessInfo& info);
		std::string BuildFailedLine(const char* app, const char* reason);

		class IReadinessSink
		{
		public:
			virtual ~IReadinessSink() = default;
			// Writes one line (adds the newline) and flushes. Returns false when the write failed.
			virtual bool WriteLine(const std::string& line) = 0;
		};

		class StdoutReadinessSink : public IReadinessSink
		{
		public:
			bool WriteLine(const std::string& line) override;
		};

		// Truncates and writes the file on each WriteLine (the reporter writes once).
		class FileReadinessSink : public IReadinessSink
		{
		public:
			explicit FileReadinessSink(const std::string& path) : mPath(path) {}
			bool WriteLine(const std::string& line) override;
		private:
			std::string mPath;
		};

		// Decides when to print. Inert unless enabled (--automation). Prints DIA_READY once when the gateway is
		// listening and the shell has loaded; DIA_FAILED once on failure. Whichever comes first wins; nothing
		// follows it. Not thread-safe (called from the editor main thread).
		class ReadinessReporter
		{
		public:
			explicit ReadinessReporter(bool enabled) : mEnabled(enabled) {}

			void AddSink(IReadinessSink* sink);   // null ignored; not owned
			void SetInfo(const ReadinessInfo& info);

			// Returns true only on the call that printed DIA_READY.
			bool Update(bool gatewayListening, bool shellReady);
			// Returns true only on the call that printed DIA_FAILED.
			bool Fail(const char* reason);

			bool Done()   const { return mDone; }      // a line was printed
			bool Failed() const { return mFailed; }

			// Number of sinks whose last write failed (for logging).
			unsigned FailedSinkWrites() const { return mFailedSinkWrites; }

		private:
			void Emit(const std::string& line);

			bool                         mEnabled;
			bool                         mDone = false;
			bool                         mFailed = false;
			unsigned                     mFailedSinkWrites = 0;
			ReadinessInfo                mInfo;
			std::string                  mApp = "CluicheEditor";
			std::string                  mSession;
			std::vector<IReadinessSink*> mSinks;
		};
	}
}
