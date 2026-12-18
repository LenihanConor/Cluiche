#include <DiaAPI/CommandRegistry/CommandMeta.h>

#include <cmath>

namespace Dia
{
	namespace API
	{
		Json::Value ValueParamToJson(const ValueParam& param, ParamJsonStyle style)
		{
			if (style == ParamJsonStyle::kFull)
			{
				Json::Value v(Json::objectValue);
				v["name"]        = param.name        ? param.name        : "";
				v["type"]        = param.type        ? param.type        : "";
				v["required"]    = param.required;
				v["description"] = param.description ? param.description : "";
				v["unit"]        = param.unit        ? param.unit        : "";
				v["hasRange"]    = param.hasRange;
				if (param.hasRange)
				{
					v["min"] = param.min;
					v["max"] = param.max;
				}
				v["enum"]        = param.enumValues  ? param.enumValues  : "";
				return v;
			}
			Json::Value pj(Json::objectValue);
			pj["name"]        = param.name        ? param.name        : "";
			pj["type"]        = param.type        ? param.type        : "string";
			pj["required"]    = param.required;
			pj["description"] = param.description ? param.description : "";
			if (param.unit != nullptr && param.unit[0] != '\0') pj["unit"] = param.unit;
			// Range is omitted when either bound is NaN/inf: JSON has no representation for them.
			if (param.hasRange && std::isfinite(param.min) && std::isfinite(param.max))
			{
				pj["min"] = param.min;
				pj["max"] = param.max;
			}
			if (param.enumValues != nullptr) pj["values"] = param.enumValues;
			return pj;
		}

		void CommandMetaToJson(const CommandMeta& meta, Json::Value& out, ParamJsonStyle style)
		{
			out["description"] = meta.description ? meta.description : "";
			out["category"]    = meta.category    ? meta.category    : "";
			out["owner"]       = meta.owner       ? meta.owner       : "";
			out["noArgs"]      = meta.noArgs;
			out["effect"]      = CommandEffectToString(meta.effect);
			Json::Value params(Json::arrayValue);
			if (meta.params != nullptr)
			{
				for (unsigned int i = 0; i < meta.paramCount; ++i)
				{
					params.append(ValueParamToJson(meta.params[i], style));
				}
			}
			out["params"] = params;
		}
	} // namespace API
} // namespace Dia
