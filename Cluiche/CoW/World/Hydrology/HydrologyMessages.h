#pragma once
// Hand-written POD (no cow_worldsim.diagamemessages or `dia codegen messages` output exists for CoW yet), following
// WeatherMessages.h. Bus messages must stay trivially copyable.
#include <DiaCore/CRC/StringCRC.h>
#include <cstdint>

namespace CoW {

// Published by the hydrology stage once per committed live step (never during spin-up). A notification only: subscribers
// read the committed snapshot in response.
struct HydrologyUpdated
{
    static inline const Dia::Core::StringCRC kTypeId{ "CoW.HydrologyUpdated" };
    uint64_t week = 0;
};

} // namespace CoW
