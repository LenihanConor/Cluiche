#include "EditorGateway.h"

#include <DiaDebugServer/DebugServer.h>
#include <DiaDebugServer/SimHelpInfo.h>
#include <DiaEditor/EditorActions/EditorActionRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>

#include <cstring>
#include <exception>
#include <string>
#include <vector>

namespace Cluiche
{
	namespace Editor
	{
		namespace
		{
			const char kPortPrefix[] = "--gateway-port=";

			// Digits only, 1..65535.
			bool ParsePort(const char* text, uint16_t& out)
			{
				if (text == nullptr || text[0] == '\0')
					return false;
				uint32_t value = 0;
				for (const char* p = text; *p != '\0'; ++p)
				{
					if (*p < '0' || *p > '9')
						return false;
					value = value * 10u + static_cast<uint32_t>(*p - '0');
					if (value > 65535u)
						return false;
				}
				if (value == 0u)
					return false;
				out = static_cast<uint16_t>(value);
				return true;
			}

			std::string ToCompactString(const Json::Value& v)
			{
				Json::StreamWriterBuilder w;
				w["indentation"] = "";
				return Json::writeString(w, v);
			}

			std::string ErrorText(const Json::Value& error)
			{
				return error.isString() ? error.asString() : ToCompactString(error);
			}
		}

		void ParseGatewayArgs(int argc, const char* const* argv, GatewayOptions& out)
		{
			out = GatewayOptions();
			if (argv == nullptr)
				return;
			const size_t prefixLen = sizeof(kPortPrefix) - 1;
			for (int i = 1; i < argc; ++i)
			{
				const char* arg = argv[i];
				if (arg == nullptr)
					continue;
				if (std::strcmp(arg, "--automation") == 0)
				{
					out.automation = true;
				}
				else if (std::strncmp(arg, kPortPrefix, prefixLen) == 0)
				{
					uint16_t port = 0;
					if (ParsePort(arg + prefixLen, port))
					{
						out.port            = port;
						out.hasPortOverride = true;
						out.portInvalid     = false;
					}
					else
					{
						out.hasPortOverride = false;
						out.portInvalid     = true;
					}
				}
			}
		}

		EditorGateway::EditorGateway(Dia::DebugServer::DebugServer& server, Dia::Editor::EditorActionRegistry* registry)
			: mServer(server)
			, mRegistry(registry)
			, mPending(new Dia::DebugServer::SimRequestEvent[kMaxPending])
			, mReply(new Dia::DebugServer::SimReplyEvent())
		{
		}

		EditorGateway::~EditorGateway() = default;

		bool EditorGateway::PostRequest(const Dia::DebugServer::SimRequestEvent& request)
		{
			if (mPendingCount >= kMaxPending)
			{
				DIA_LOG_WARNING("EditorGateway", "EditorGateway: request %u rejected, queue full (%u pending)",
					request.requestId, mPendingCount);
				return false;
			}
			const uint32_t slot = (mPendingHead + mPendingCount) % kMaxPending;
			std::memcpy(&mPending[slot], &request, sizeof(request));
			++mPendingCount;
			return true;
		}

		uint64_t EditorGateway::ComputeSignature() const
		{
			// FNV-1a over count + each action-name CRC, in manifest order.
			uint64_t h = 14695981039346656037ull;
			auto mix = [&h](uint32_t v)
			{
				for (int i = 0; i < 4; ++i)
				{
					h ^= (v >> (i * 8)) & 0xFFu;
					h *= 1099511628211ull;
				}
			};
			if (mRegistry == nullptr)
				return h;
			const Dia::Editor::EditorActionManifest& manifest = mRegistry->GetManifest();
			const unsigned int count = manifest.GetCount();
			mix(count);
			for (unsigned int i = 0; i < count; ++i)
				mix(manifest.GetAt(i).name.Value());
			return h;
		}

		bool EditorGateway::RefreshAnnouncementsIfChanged()
		{
			if (mHasSignature && ComputeSignature() == mAnnouncedSignature)
				return false;
			DIA_LOG_INFO("EditorGateway", "EditorGateway: registered editor actions changed, re-announcing");
			RebuildAnnouncements();
			return true;
		}

		uint32_t EditorGateway::RebuildAnnouncements()
		{
			mAnnouncedSignature = ComputeSignature();
			mHasSignature       = true;

			if (mRegistry == nullptr)
			{
				mServer.ReplaceSimHosted(nullptr, 0);
				DIA_LOG_WARNING("EditorGateway", "EditorGateway: no action registry, announcement table cleared");
				return 0;
			}

			const Dia::Editor::EditorActionManifest& manifest = mRegistry->GetManifest();
			const unsigned int count = manifest.GetCount();

			// Help is ~7 KB per entry: heap. ReplaceSimHosted copies it, so it only lives for this call.
			std::vector<Dia::DebugServer::SimHelpStored> help(count);
			std::vector<Dia::DebugServer::SimHostedName> names;
			names.reserve(count);

			for (unsigned int i = 0; i < count; ++i)
			{
				const Dia::Editor::EditorActionEntry& entry = manifest.GetAt(i);
				const char* name = entry.name.AsChar();
				if (name == nullptr || name[0] == '\0')
					continue;

				std::memset(&help[i], 0, sizeof(help[i]));
				Dia::DebugServer::SimHelpInfo info{ entry.GetMeta() };
				Dia::DebugServer::SimHelpResult result = Dia::DebugServer::CopyHelp(info, help[i]);
				if (result != Dia::DebugServer::SimHelpResult::Ok)
				{
					// Fall back to minimal help (name as description, no params) so the action still takes the
					// deferred path; the full metadata is still listed through DiaAPI.
					DIA_LOG_WARNING("EditorGateway", "EditorGateway: help for '%s' rejected (%s), announcing with minimal help",
						name, Dia::DebugServer::SimHelpResultText(result));
					Dia::DebugServer::SimHelpInfo minimal;
					minimal.meta.description = name;
					minimal.meta.category    = entry.meta.category;
					minimal.meta.effect      = entry.meta.effect;
					result = Dia::DebugServer::CopyHelp(minimal, help[i]);
					if (result != Dia::DebugServer::SimHelpResult::Ok)
					{
						minimal.meta.category = nullptr;
						result = Dia::DebugServer::CopyHelp(minimal, help[i]);
					}
					if (result != Dia::DebugServer::SimHelpResult::Ok)
					{
						DIA_LOG_ERROR("EditorGateway", "EditorGateway: '%s' not announced (%s); it stays on the DiaAPI fallback",
							name, Dia::DebugServer::SimHelpResultText(result));
						continue;
					}
				}

				Dia::DebugServer::SimHostedName n;
				std::memset(&n, 0, sizeof(n));
				strncpy_s(n.name, sizeof(n.name), name, _TRUNCATE);
				n.kind = KindFor(entry);
				n.help = &help[i];
				names.push_back(n);
			}

			const uint32_t announced = static_cast<uint32_t>(names.size());
			if (!mServer.ReplaceSimHosted(names.empty() ? nullptr : names.data(), announced))
			{
				DIA_LOG_ERROR("EditorGateway", "EditorGateway: DebugServer refused %u announced actions; they stay on the DiaAPI fallback",
					announced);
				return 0;
			}
			DIA_LOG_INFO("EditorGateway", "EditorGateway: announced %u editor actions", announced);
			return announced;
		}

		uint32_t EditorGateway::Drain()
		{
			if (mPendingCount == 0)
				return 0;

			DIA_PROFILE_SCOPE("EditorGateway.Drain", Dia::Observation::Profile::Category::kDiaApplicationFlow);

			// Only the requests queued before this drain; PostRequest is not reachable from an action handler.
			uint32_t answered = 0;
			const uint32_t toDrain = mPendingCount;
			for (uint32_t i = 0; i < toDrain && mPendingCount > 0; ++i)
			{
				const uint32_t slot = mPendingHead;
				mPendingHead = (mPendingHead + 1) % kMaxPending;
				--mPendingCount;
				Answer(mPending[slot]);
				++answered;
			}
			return answered;
		}

		const Dia::Editor::EditorActionEntry* EditorGateway::FindEntry(uint32_t nameCrc) const
		{
			if (mRegistry == nullptr)
				return nullptr;
			const Dia::Editor::EditorActionManifest& manifest = mRegistry->GetManifest();
			for (unsigned int i = 0; i < manifest.GetCount(); ++i)
			{
				if (manifest.GetAt(i).name.Value() == nameCrc)
					return &manifest.GetAt(i);
			}
			return nullptr;
		}

		void EditorGateway::Answer(const Dia::DebugServer::SimRequestEvent& request)
		{
			Dia::DebugServer::SimReplyEvent& reply = *mReply;

			const Dia::Editor::EditorActionEntry* entry = FindEntry(request.nameCrc);
			if (entry == nullptr)
			{
				DIA_LOG_WARNING("EditorGateway", "EditorGateway: request %u names an action that is no longer registered (crc 0x%08x)",
					request.requestId, request.nameCrc);
				reply.requestId = request.requestId;
				reply.status    = static_cast<uint32_t>(Dia::DebugServer::SimReplyStatus::UnknownName);
				reply.json[0]   = '\0';
				mServer.CompleteSimReply(reply);
				return;
			}

			// Copy the name: the action may unload its owner (and so this manifest entry).
			const Dia::Core::StringCRC name = entry->name;

			Json::Value params(Json::objectValue);
			const void* nul = std::memchr(request.json, 0, Dia::DebugServer::kSimPayloadBytes);
			if (nul != nullptr && request.json[0] != '\0')
			{
				Json::CharReaderBuilder builder;
				std::string errs;
				std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
				Json::Value parsed;
				if (reader->parse(request.json, static_cast<const char*>(nul), &parsed, &errs))
					params = parsed;
				else
					DIA_LOG_WARNING("EditorGateway", "EditorGateway: '%s' params are not valid JSON, using {}", name.AsChar());
			}

			Json::Value envelope;
			try
			{
				envelope = MakeEnvelope(mRegistry->ExecuteAction(name, params));
			}
			catch (const std::exception& e)
			{
				DIA_LOG_ERROR("EditorGateway", "EditorGateway: action '%s' threw: %s", name.AsChar(), e.what());
				envelope = Json::Value(Json::objectValue);
				envelope["success"] = false;
				envelope["error"]   = "handler threw";
			}
			catch (...)
			{
				DIA_LOG_ERROR("EditorGateway", "EditorGateway: action '%s' threw a non-standard exception", name.AsChar());
				envelope = Json::Value(Json::objectValue);
				envelope["success"] = false;
				envelope["error"]   = "handler threw";
			}

			EnvelopeToReply(request.requestId, envelope, reply);
			const auto status = static_cast<Dia::DebugServer::SimReplyStatus>(reply.status);
			if (status == Dia::DebugServer::SimReplyStatus::HandlerFailed)
			{
				// The wire carries only "handler failed"; the action's own error is kept in the log.
				DIA_LOG_WARNING("EditorGateway", "EditorGateway: action '%s' failed: %s",
					name.AsChar(), ErrorText(envelope["error"]).c_str());
			}
			else if (status == Dia::DebugServer::SimReplyStatus::TooLarge)
			{
				DIA_LOG_WARNING("EditorGateway", "EditorGateway: action '%s' result exceeds the %u byte reply cap",
					name.AsChar(), Dia::DebugServer::kSimPayloadBytes);
			}
			mServer.CompleteSimReply(reply);
		}

		Dia::DebugServer::SimKind EditorGateway::KindFor(const Dia::Editor::EditorActionEntry& entry)
		{
			return (entry.meta.effect == Dia::API::CommandEffect::kObserve)
				? Dia::DebugServer::SimKind::Query
				: Dia::DebugServer::SimKind::Command;
		}

		Json::Value EditorGateway::MakeEnvelope(const Json::Value& result)
		{
			Json::Value envelope(Json::objectValue);
			if (result.isObject() && result.isMember("error"))
			{
				envelope["success"] = false;
				envelope["error"]   = result["error"];
			}
			else
			{
				envelope["success"] = true;
				envelope["data"]    = result;
			}
			return envelope;
		}

		void EditorGateway::EnvelopeToReply(uint32_t requestId, const Json::Value& envelope, Dia::DebugServer::SimReplyEvent& out)
		{
			out.requestId = requestId;
			out.json[0]   = '\0';

			if (!envelope.get("success", false).asBool())
			{
				out.status = static_cast<uint32_t>(Dia::DebugServer::SimReplyStatus::HandlerFailed);
				return;
			}

			// Same as the DiaAPI fallback: only object data reaches the payload.
			const Json::Value& data = envelope["data"];
			const std::string text = ToCompactString(data.isObject() ? data : Json::Value(Json::objectValue));
			if (text.size() >= Dia::DebugServer::kSimPayloadBytes)
			{
				out.status = static_cast<uint32_t>(Dia::DebugServer::SimReplyStatus::TooLarge);
				return;
			}
			std::memcpy(out.json, text.c_str(), text.size() + 1);
			out.status = static_cast<uint32_t>(Dia::DebugServer::SimReplyStatus::Ok);
		}
	}
}
