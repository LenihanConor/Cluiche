////////////////////////////////////////////////////////////////////////////////
// Filename: BgfxTestLogCapture.h
//
// Test-only RAII capture of log entries on one channel (default "BGFX"). Registers
// a sink and this thread's log buffer on construction; Flush() drains pending
// entries synchronously so they can be asserted on. Logging is active in Debug
// builds only for DIA_LOG_TRACE/DEBUG; INFO/WARNING/ERROR are always compiled in.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaObservation/Log/ISink.h>
#include <DiaObservation/Log/Logger.h>
#include <DiaObservation/Log/LogEntry.h>
#include <DiaObservation/Log/LogLevel.h>
#include <DiaCore/CRC/StringCRC.h>

#include <cstring>

namespace Dia
{
    namespace Bgfx
    {
        namespace Testing
        {
            class BgfxLogCapture : public Dia::Observation::Log::ISink
            {
            public:
                static constexpr unsigned kMaxEntries = 64;

                explicit BgfxLogCapture(const char* channel = "BGFX")
                {
                    SetLevelThreshold(Dia::Observation::Log::LogLevel::kInfo);
                    SetChannelFilter(Dia::Core::StringCRC(channel), true);
                    Dia::Observation::Log::Logger::Instance().RegisterThreadBuffer();
                    Dia::Observation::Log::Logger::Instance().RegisterSink(this);
                }

                ~BgfxLogCapture() override
                {
                    Dia::Observation::Log::Logger::Instance().FlushSync();
                    Dia::Observation::Log::Logger::Instance().UnregisterSink(this);
                    Dia::Observation::Log::Logger::Instance().UnregisterThreadBuffer();
                }

                BgfxLogCapture(const BgfxLogCapture&) = delete;
                BgfxLogCapture& operator=(const BgfxLogCapture&) = delete;

                void OnLogEntry(const Dia::Observation::Log::LogEntry& entry) override
                {
                    if (mCount < kMaxEntries)
                        mEntries[mCount++] = entry;
                }

                const char* GetName() const override { return "BgfxLogCapture"; }

                // Drains this thread's pending entries into the capture.
                void Flush() { Dia::Observation::Log::Logger::Instance().FlushSync(); }

                void Clear() { Flush(); mCount = 0; }

                // Flushes, then counts entries at `level` whose message contains `substring`
                // (nullptr = any message).
                unsigned Count(Dia::Observation::Log::LogLevel level, const char* substring = nullptr)
                {
                    Flush();
                    unsigned n = 0;
                    for (unsigned i = 0; i < mCount; ++i)
                    {
                        if (mEntries[i].level != level)
                            continue;
                        if (substring != nullptr && std::strstr(mEntries[i].message, substring) == nullptr)
                            continue;
                        ++n;
                    }
                    return n;
                }

                unsigned Warnings(const char* substring = nullptr) { return Count(Dia::Observation::Log::LogLevel::kWarning, substring); }
                unsigned Errors(const char* substring = nullptr) { return Count(Dia::Observation::Log::LogLevel::kError, substring); }

            private:
                Dia::Observation::Log::LogEntry mEntries[kMaxEntries];
                unsigned mCount = 0;
            };
        } // namespace Testing
    } // namespace Bgfx
} // namespace Dia
