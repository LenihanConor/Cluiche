////////////////////////////////////////////////////////////////////////////////
// Filename: CommandEffect.h
// Description: Effect classification and per-call risk types for DiaAPI commands
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaCore/Json/external/json/json.h>
#include <cstdint>
#include <functional>

namespace Dia
{
	namespace API
	{
		// What a command does to the world. Callers treat kUnspecified as kControl.
		enum class CommandEffect : uint8_t
		{
			kUnspecified = 0,
			kObserve,
			kControl,
			kDestructive
		};

		// "unspecified" | "observe" | "control" | "destructive"
		const char* CommandEffectToString(CommandEffect e);

		struct CommandRisk
		{
			bool risky = false;
			char description[256] = {};
		};

		// Per-call check. Receives the call's params; the owner supplies any context it needs.
		using CommandRiskCheck = std::function<CommandRisk(const Json::Value& params)>;
	} // namespace API
} // namespace Dia
