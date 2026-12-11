#pragma once

// Observation channel for DiaToonShading (logs on cook or load failures).
// Usage: DIA_LOG_ERROR("TOON", "message %s", value)

namespace Dia::ToonShading
{
    // Channel name for DiaObservation logs.
    constexpr const char* kLogChannel = "TOON";
}
