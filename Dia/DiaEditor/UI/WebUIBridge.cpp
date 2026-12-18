#include "DiaEditor/UI/WebUIBridge.h"

#include <DiaCore/Core/Assert.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaCore/UI/IJSBridge.h>
#include "DiaEditor/MVC/EditorViewController.h"

#include <sstream>

namespace Dia
{
	namespace Editor
	{
		static const char* kEditorCallName = "DiaEditor_call";

		WebUIBridge::WebUIBridge(Dia::Core::IJSBridge* uiSystem)
			: mUISystem(uiSystem)
			, mController(nullptr)
		{
		}

		WebUIBridge::~WebUIBridge()
		{
			if (mUISystem && mController)
				mUISystem->UnregisterJSHandler(kEditorCallName);
		}

		void WebUIBridge::Initialize(EditorViewController* controller)
		{
			DIA_ASSERT(controller != nullptr, "WebUIBridge: controller must not be null");
			mController = controller;

			DIA_LOG_INFO("Editor", "WebUIBridge: Initialize uiSystem=%p controller=%p", mUISystem, controller);
			if (mUISystem)
			{
				mUISystem->RegisterJSHandler(kEditorCallName,
					[this](const std::string& argsJson) { return HandleEditorCall(argsJson); });
				DIA_LOG_INFO("Editor", "WebUIBridge: Registered JS handler '%s'", kEditorCallName);
			}
			else
			{
				DIA_LOG_WARNING("Editor", "WebUIBridge: uiSystem is null, JS handler not registered");
			}

		}

		void WebUIBridge::RegisterEventHandler(const Dia::Core::StringCRC& eventType, EventHandler handler)
		{
			if (mEventHandlers.IsFull())
			{
				DIA_LOG_ERROR("Editor", "WebUIBridge: Cannot register event handler '%s' - max capacity (%u) reached", eventType.AsChar(), kMaxHandlers);
				return;
			}
			DIA_LOG_INFO("Editor", "WebUIBridge: RegisterEventHandler '%s' (count=%u)", eventType.AsChar(), mEventHandlers.Size() + 1);
			EventEntry entry;
			entry.eventType = eventType;
			entry.handler = handler;
			mEventHandlers.Add(entry);
		}

		void WebUIBridge::RegisterRequestHandler(const Dia::Core::StringCRC& eventType, RequestHandler handler)
		{
			if (mRequestHandlers.IsFull())
			{
				DIA_LOG_ERROR("Editor", "WebUIBridge: Cannot register request handler '%s' - max capacity (%u) reached", eventType.AsChar(), kMaxHandlers);
				return;
			}
			DIA_LOG_INFO("Editor", "WebUIBridge: RegisterRequestHandler '%s' (count=%u)", eventType.AsChar(), mRequestHandlers.Size() + 1);
			RequestEntry entry;
			entry.eventType = eventType;
			entry.handler = handler;
			mRequestHandlers.Add(entry);
		}

		void WebUIBridge::UnregisterEventHandler(const Dia::Core::StringCRC& eventType)
		{
			for (unsigned int i = 0; i < mEventHandlers.Size(); ++i)
			{
				if (mEventHandlers[i].eventType == eventType)
				{
					DIA_LOG_INFO("Editor", "WebUIBridge: UnregisterEventHandler '%s'", eventType.AsChar());
					mEventHandlers.RemoveAt(i);
					return;
				}
			}
		}

		void WebUIBridge::UnregisterRequestHandler(const Dia::Core::StringCRC& eventType)
		{
			for (unsigned int i = 0; i < mRequestHandlers.Size(); ++i)
			{
				if (mRequestHandlers[i].eventType == eventType)
				{
					DIA_LOG_INFO("Editor", "WebUIBridge: UnregisterRequestHandler '%s'", eventType.AsChar());
					mRequestHandlers.RemoveAt(i);
					return;
				}
			}
		}

		Json::Value WebUIBridge::InvokeRequestHandler(const Dia::Core::StringCRC& eventType, const Json::Value& data) const
		{
			for (unsigned int i = 0; i < mRequestHandlers.Size(); ++i)
			{
				if (mRequestHandlers[i].eventType == eventType)
					return mRequestHandlers[i].handler(data);
			}
			return Json::Value{};
		}

		void WebUIBridge::NotifyUIDataChanged(const char* topic, const Json::Value& data)
		{
			if (!mUISystem || topic == nullptr)
			{
				DIA_LOG_WARNING("Editor", "WebUIBridge: NotifyUIDataChanged skipped (uiSystem=%p topic=%s)", mUISystem, topic ? topic : "(null)");
				return;
			}

			Json::Value envelope;
			envelope["topic"] = topic;
			envelope["data"] = data;

			Json::StreamWriterBuilder writer;
			writer["indentation"] = "";
			std::string json = Json::writeString(writer, envelope);
			if (strcmp(topic, "console_entries") != 0 && strcmp(topic, "core_metrics") != 0 && strcmp(topic, "game_connection_heartbeat") != 0
				&& strcmp(topic, "perf_inspector.timing") != 0 && strcmp(topic, "live.streams") != 0)
				DIA_LOG_INFO("Editor", "WebUIBridge: NotifyUIDataChanged topic='%s' payload=%u bytes", topic, static_cast<unsigned>(json.size()));
			mUISystem->CallJSFunction("DiaEditor_onDataChanged", json.c_str());
		}

		void WebUIBridge::SendResponse(const std::string& reqId, const Json::Value& result)
		{
			if (!mUISystem)
			{
				DIA_LOG_WARNING("Editor", "WebUIBridge: SendResponse skipped (uiSystem is null) reqId='%s'", reqId.c_str());
				return;
			}

			Json::Value envelope;
			envelope["reqId"] = reqId;
			envelope["result"] = result;

			Json::StreamWriterBuilder writer;
			writer["indentation"] = "";
			std::string json = Json::writeString(writer, envelope);
			DIA_LOG_DEBUG("Editor", "WebUIBridge: SendResponse reqId='%s' payload=%u bytes", reqId.c_str(), static_cast<unsigned>(json.size()));
			mUISystem->CallJSFunction("DiaEditor_onResponse", json.c_str());
		}

		std::string WebUIBridge::HandleEditorCall(const std::string& argsJson)
		{
			Json::Value args;
			Json::CharReaderBuilder builder;
			std::string errors;
			std::istringstream stream(argsJson);
			if (!Json::parseFromStream(builder, stream, &args, &errors))
			{
				DIA_LOG_ERROR("Editor", "WebUIBridge: HandleEditorCall failed to parse JSON: %s", errors.c_str());
				return "{\"error\":\"invalid json\"}";
			}

			const std::string& eventTypeStr = args.get("type", "").asString();
			Dia::Core::StringCRC eventType(eventTypeStr.c_str());
			const Json::Value& data = args["data"];
			const std::string reqId = args.get("reqId", "").asString();

			DIA_LOG_DEBUG("Editor", "WebUIBridge: HandleEditorCall type='%s' reqId='%s'", eventTypeStr.c_str(), reqId.c_str());

			if (!reqId.empty())
			{
				for (unsigned int i = 0; i < mRequestHandlers.Size(); ++i)
				{
					if (mRequestHandlers[i].eventType == eventType)
					{
						DIA_LOG_DEBUG("Editor", "WebUIBridge: Matched request handler for '%s'", eventTypeStr.c_str());
						Json::Value result = mRequestHandlers[i].handler(data);
						SendResponse(reqId, result);
						return "{}";
					}
				}
				DIA_LOG_ERROR("Editor",
					"WebUIBridge: No request handler for '%s' (reqId='%s', %u handlers registered). "
					"Returning {ok:false, error:'no handler'} so caller can surface the failure.",
					eventTypeStr.c_str(), reqId.c_str(), mRequestHandlers.Size());
				Json::Value err;
				err["ok"]    = false;
				err["error"] = "no handler registered for '" + eventTypeStr + "'";
				SendResponse(reqId, err);
				return "{}";
			}

			static const Dia::Core::StringCRC kUILog("editor.ui_log");
			if (eventType == kUILog)
			{
				const std::string source = data.get("source", "ui").asString();
				const std::string msg    = data.get("msg", "").asString();
				DIA_LOG_INFO("EditorUI", "[%s] %s", source.c_str(), msg.c_str());
				return "{}";
			}

			if (mController != nullptr)
				mController->OnUIEvent(eventType, data);

			bool handled = false;
			for (unsigned int i = 0; i < mEventHandlers.Size(); ++i)
			{
				if (mEventHandlers[i].eventType == eventType)
				{
					mEventHandlers[i].handler(data);
					handled = true;
				}
			}
			if (!handled)
				DIA_LOG_WARNING("Editor", "WebUIBridge: No event handler found for '%s'", eventTypeStr.c_str());

			return "{}";
		}
	}
}
