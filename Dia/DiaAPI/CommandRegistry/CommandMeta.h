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

		// Param JSON shapes (one writer, two shapes; both pinned by tests).
		//   kCompact (editor manifest): name, type (default "string"), required, description;
		//            unit only when non-empty, min/max only when hasRange and both finite, "values" only when set.
		//   kFull (DebugServer list_commands): name, type (default ""), required, description, unit, hasRange and
		//            "enum" always present ("" when unset); min/max only when hasRange.
		enum class ParamJsonStyle
		{
			kCompact,
			kFull
		};

		// Serialise one param in the given style.
		Json::Value ValueParamToJson(const ValueParam& param, ParamJsonStyle style = ParamJsonStyle::kCompact);

		// Adds description, category, owner, noArgs, effect, params[] to an existing object.
		void CommandMetaToJson(const CommandMeta& meta, Json::Value& out, ParamJsonStyle style = ParamJsonStyle::kCompact);
	} // namespace API
} // namespace Dia
