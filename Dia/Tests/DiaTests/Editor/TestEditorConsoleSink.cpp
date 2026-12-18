// TestEditorConsoleSink.cpp - the console sink runs on the log drain thread, which holds the logger registry lock.
// It must never call into the UI bridge from there (the bridge takes the CEF system lock, which the main thread holds
// while pumping CEF; that was a three-way deadlock with the WebSocket worker's UnregisterThreadBuffer).
// Entries are queued by OnLogEntry and sent by Pump() on the caller's (main) thread.

#include <gtest/gtest.h>
#include <DiaEditor/Sinks/EditorConsoleSink.h>
#include <DiaEditor/UI/WebUIBridge.h>
#include <DiaCore/UI/IJSBridge.h>
#include <DiaObservation/Log/LogEntry.h>

#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace Dia::Editor;
using Dia::Observation::Log::LogEntry;
using Dia::Observation::Log::LogLevel;

namespace
{
	class RecordingBridge : public Dia::Core::IJSBridge
	{
	public:
		std::vector<std::thread::id> callerThreads;
		std::vector<std::string> payloads;

		void CallJSFunction(const char*, const char* argsJson) override
		{
			callerThreads.push_back(std::this_thread::get_id());
			payloads.push_back(argsJson ? argsJson : "");
		}
	};

	LogEntry MakeEntry(const char* message)
	{
		LogEntry e{};
		e.level = LogLevel::kInfo;
		strncpy_s(e.message, message, _TRUNCATE);
		return e;
	}
}

TEST(EditorConsoleSink, OnLogEntryFromOtherThread_DoesNotCallBridge)
{
	RecordingBridge js;
	WebUIBridge bridge(&js);
	EditorConsoleSink sink;
	sink.SetBridge(&bridge);
	sink.NotifyConsoleReady();

	std::thread drain([&] { sink.OnLogEntry(MakeEntry("from drain thread")); });
	drain.join();

	EXPECT_TRUE(js.payloads.empty());
}

TEST(EditorConsoleSink, Pump_SendsQueuedEntriesOnCallingThread)
{
	RecordingBridge js;
	WebUIBridge bridge(&js);
	EditorConsoleSink sink;
	sink.SetBridge(&bridge);
	sink.NotifyConsoleReady();

	std::thread drain([&] { sink.OnLogEntry(MakeEntry("first")); sink.OnLogEntry(MakeEntry("second")); });
	drain.join();
	sink.Pump();

	ASSERT_EQ(js.payloads.size(), 2u);
	EXPECT_NE(js.payloads[0].find("first"), std::string::npos);
	EXPECT_NE(js.payloads[1].find("second"), std::string::npos);
	EXPECT_EQ(js.callerThreads[0], std::this_thread::get_id());
}

TEST(EditorConsoleSink, Pump_BeforeConsoleReady_HoldsEntriesUntilReady)
{
	RecordingBridge js;
	WebUIBridge bridge(&js);
	EditorConsoleSink sink;
	sink.SetBridge(&bridge);

	sink.OnLogEntry(MakeEntry("early"));
	sink.Pump();
	EXPECT_TRUE(js.payloads.empty());

	sink.NotifyConsoleReady();
	sink.Pump();
	ASSERT_EQ(js.payloads.size(), 1u);
	EXPECT_NE(js.payloads[0].find("early"), std::string::npos);
}

TEST(EditorConsoleSink, QueueOverflow_ReportsDroppedCount)
{
	RecordingBridge js;
	WebUIBridge bridge(&js);
	EditorConsoleSink sink;
	sink.SetBridge(&bridge);
	sink.NotifyConsoleReady();

	for (int i = 0; i < 1000; ++i)
		sink.OnLogEntry(MakeEntry("flood"));
	sink.Pump();

	ASSERT_FALSE(js.payloads.empty());
	EXPECT_NE(js.payloads.back().find("Dropped"), std::string::npos);
}
