////////////////////////////////////////////////////////////////////////////////
// Filename: CommandMeta.h
// Description: Shared command metadata and its single JSON listing shape
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaAPI/CommandRegistry/CommandEffect.h>
#include <DiaAPI/CommandRegistry/ValueParam.h>
#include <DiaCore/Json/external/json/json.h>

namespace Dia
{
	namespace API
	{
		struct CommandMeta
		{
			const char*       description = nullptr;   // required, non-empty
			const char*       category    = nullptr;   // e.g. "cells", "manifest"
			const char*       owner       = nullptr;   // registering system
			const ValueParam* params      = nullptr;   // caller-owned array
			unsigned int      paramCount  = 0;
			bool              noArgs      = false;
			CommandEffect     effect      = CommandEffect::kUnspecified;
		};

		// Serialise one param: name, type, required, description, plus unit/min/max/values only when set.
		Json::Value ValueParamToJson(const ValueParam& param);

		// Adds description, category, owner, noArgs, effect, params[] to an existing object.
		void CommandMetaToJson(const CommandMeta& meta, Json::Value& out);
	} // namespace API
} // namespace Dia
