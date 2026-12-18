#pragma once

#include <DiaAPI/CommandRegistry/CommandMeta.h>
#include <DiaAPI/CommandRegistry/ValueParam.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/Json/external/json/json.h>
#include <functional>

namespace Dia
{
	namespace Editor
	{
		enum class DispatchThread
		{
			kMainThread,    // action queued to main thread; caller blocks on future
			kCallerThread   // action executes inline on calling thread (read-only only)
		};

		// Single parameter definition for an action (shared with DiaAPI)
		using EditorActionParam = Dia::API::ValueParam;

		// Param schema: up to 8 params per action (PD-004: DiaCore containers, no STL)
		struct EditorActionParamSchema
		{
			static const unsigned int kMaxParams = 8;
			Dia::Core::Containers::DynamicArrayC<EditorActionParam, kMaxParams> params;
		};

		// Handler signature: receives JSON params, returns JSON result
		using ActionHandler = std::function<Json::Value(const Json::Value& params)>;

		// Shared command metadata (description/category/owner/params/effect)
		using CommandMeta   = Dia::API::CommandMeta;
		using CommandEffect = Dia::API::CommandEffect;

		// Full descriptor for one registered action.
		// meta.params / meta.paramCount point at a caller-owned array that only has to live for the
		// RegisterAction call (the registry copies it). At most EditorActionParamSchema::kMaxParams.
		// kCallerThread actions must set meta.effect = kObserve (enforced by RegisterAction).
		struct EditorActionDescriptor
		{
			Dia::Core::StringCRC    name;                           // e.g. StringCRC("project.open_path")
			CommandMeta             meta;
			DispatchThread          dispatchThread = DispatchThread::kMainThread;
			ActionHandler           handler;
			// Optional per-call risk check (empty = never risky). Read-only hook; may run on any
			// caller thread, so the owner must make it thread-safe.
			Dia::API::CommandRiskCheck riskCheck;
		};

	} // namespace Editor
} // namespace Dia
