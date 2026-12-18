#include "DiaEditor/Sinks/EditorConsoleSink.h"

#include "DiaEditor/UI/WebUIBridge.h"
#include <DiaObservation/Log/LogLevel.h>
#include <DiaCore/Strings/String128.h>
#include <DiaCore/Json/external/json/json.h>

#include <time.h>
#include <stdio.h>

namespace Dia
{
	namespace Editor
	{
		static const char* kTopicConsoleEntries = "console_entries";

		EditorConsoleSink::EditorConsoleSink()
			: mBridge(nullptr)
			, mReady(false)
			, mNextEntryId(1)
			, mQueuedCount(0)
			, mDroppedCount(0)
		{
		}

		void EditorConsoleSink::SetBridge(WebUIBridge* bridge)
		{
			mBridge = bridge;
			mReady = false;
		}

		void EditorConsoleSink::OnLogEntry(const Dia::Observation::Log::LogEntry& entry)
		{
			const char* level = Dia::Observation::Log::LogLevelToString(entry.level);

			std::lock_guard<std::mutex> lock(mQueueMutex);
			if (mQueuedCount < kMaxQueued)
			{
				PendingEntry& pending = mQueue[mQueuedCount++];
				pending.level = level;
				pending.message = entry.message;
			}
			else
			{
				++mDroppedCount;
			}
		}

		void EditorConsoleSink::Pump()
		{
			if (!mReady || mBridge == nullptr)
				return;

			unsigned int count = 0;
			unsigned int dropped = 0;
			{
				std::lock_guard<std::mutex> lock(mQueueMutex);
				count = mQueuedCount;
				dropped = mDroppedCount;
				for (unsigned int i = 0; i < count; ++i)
					mSendBuffer[i] = mQueue[i];
				mQueuedCount = 0;
				mDroppedCount = 0;
			}

			for (unsigned int i = 0; i < count; ++i)
				FormatAndSend(mSendBuffer[i].level.AsCStr(), mSendBuffer[i].message.AsCStr());

			if (dropped > 0)
			{
				Dia::Core::Containers::String128 msg("EditorConsoleSink: Dropped %u log entries", dropped);
				FormatAndSend("warning", msg.AsCStr());
			}
		}

		void EditorConsoleSink::FormatAndSend(const char* level, const char* message)
		{
			time_t now = time(nullptr);
			struct tm local;
			localtime_s(&local, &now);
			char timestamp[16];
			snprintf(timestamp, sizeof(timestamp), "%02d:%02d:%02d",
				local.tm_hour, local.tm_min, local.tm_sec);

			Json::Value entry;
			entry["id"] = mNextEntryId++;
			entry["level"] = level;
			entry["message"] = message;
			entry["timestamp"] = timestamp;
			entry["source"] = "editor";

			mBridge->NotifyUIDataChanged(kTopicConsoleEntries, entry);
		}

		void EditorConsoleSink::NotifyConsoleReady()
		{
			if (mBridge == nullptr)
				return;

			mReady = true;
			Pump();
		}
	}
}
