#pragma once

#include <DiaObservation/Log/ISink.h>
#include <DiaCore/Strings/String32.h>
#include <DiaCore/Strings/String1024.h>

#include <atomic>
#include <mutex>

namespace Dia
{
	namespace Editor
	{
		class WebUIBridge;

		class EditorConsoleSink : public Dia::Observation::Log::ISink
		{
		public:
			EditorConsoleSink();

			void SetBridge(WebUIBridge* bridge);

			void OnLogEntry(const Dia::Observation::Log::LogEntry& entry) override;
			const char* GetName() const override { return "EditorConsole"; }

			// Called from the main thread once the console panel is up.
			void NotifyConsoleReady();

			// Sends queued entries to the UI. Main thread only, outside any CEF/UI lock.
			// OnLogEntry runs on the log drain thread while the logger registry lock is held, so it must not
			// call into the UI bridge itself (the bridge takes the CEF system lock the main thread holds
			// while pumping CEF; blocking the drain thread there deadlocked with WebSocket worker teardown).
			void Pump();

		private:
			struct PendingEntry
			{
				Dia::Core::Containers::String32 level;
				Dia::Core::Containers::String1024 message;
			};

			void FormatAndSend(const char* level, const char* message);

			WebUIBridge* mBridge;
			std::atomic<bool> mReady;
			unsigned int mNextEntryId;     // main thread only (Pump)

			static const unsigned int kMaxQueued = 256;
			std::mutex mQueueMutex;        // guards the queue below; never held while calling the bridge
			PendingEntry mQueue[kMaxQueued];
			unsigned int mQueuedCount;
			unsigned int mDroppedCount;
			PendingEntry mSendBuffer[kMaxQueued];  // main-thread scratch for Pump
		};
	}
}
