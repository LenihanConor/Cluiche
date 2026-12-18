#pragma once

#include "../EditorLaunchOptions.h"

#include <DiaDebugServer/ISimRequestSink.h>
#include <DiaDebugServer/SimHostedTypes.h>
#include <DiaEditor/EditorActions/EditorActionManifest.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <memory>

namespace Dia
{
	namespace DebugServer { class DebugServer; }
	namespace Editor { class EditorActionRegistry; }
}

namespace Cluiche
{
	namespace Editor
	{
		// Command-line options read by EditorGatewayModule (EAU-002, EAU-005).
		struct GatewayOptions
		{
			bool     automation      = false;   // --automation present
			bool     hasPortOverride = false;   // --gateway-port=<n> present and valid
			bool     portInvalid     = false;   // --gateway-port= present but not a port in 1..65535
			uint16_t port            = 0;       // the override, when hasPortOverride
		};

		// Parses argv[1..argc-1] (argv[0] is the exe and is skipped). Unknown arguments are ignored.
		void ParseGatewayArgs(int argc, const char* const* argv, GatewayOptions& out);

		// Maps the shared launch options onto the gateway view of them.
		void GatewayOptionsFrom(const EditorLaunchOptions& launch, GatewayOptions& out);

		// The editor side of the deferred dispatch (EAU-004), kept free of the module lifecycle so it can be tested
		// against an in-memory DebugServer (no socket).
		//
		//   RebuildAnnouncements(): announces every action of the registry's manifest as a sim-hosted name, so the
		//                           DebugServer routes it to PostRequest instead of the DiaAPI fallback.
		//   PostRequest():          (called by DebugServer::Tick, main thread) copies the request into a small queue.
		//   Drain():                (main thread, after Tick) runs each queued action through
		//                           EditorActionRegistry::ExecuteAction, outside any DiaAPI lock, and answers it with
		//                           DebugServer::CompleteSimReply in the same frame.
		//
		// Main thread only; no locking.
		class EditorGateway : public Dia::DebugServer::ISimRequestSink
		{
		public:
			static const unsigned int kMaxPending = 16;

			EditorGateway(Dia::DebugServer::DebugServer& server, Dia::Editor::EditorActionRegistry* registry);
			~EditorGateway() override;

			EditorGateway(const EditorGateway&) = delete;
			EditorGateway& operator=(const EditorGateway&) = delete;

			void SetRegistry(Dia::Editor::EditorActionRegistry* registry) { mRegistry = registry; }

			// ISimRequestSink. False (Warning log) when the queue is full; DebugServer then answers "sim busy".
			bool PostRequest(const Dia::DebugServer::SimRequestEvent& request) override;

			// Replaces the DebugServer's sim-hosted table with the manifest's actions. Returns the number of names
			// announced; 0 with an Error log if the DebugServer refused the set (the actions then stay on the DiaAPI
			// fallback). A null registry clears the table.
			uint32_t RebuildAnnouncements();

			// Rebuilds the announcements when the registered action set differs from the one last announced (plug-in
			// load/unload). Cheap per-frame check: a hash of the manifest's action-name CRCs. Call it AFTER Drain(), never
			// from inside an action handler, so the rebuild cannot touch a request still in flight. True if it rebuilt.
			bool RefreshAnnouncementsIfChanged();

			// Executes and answers every queued request. Returns the number answered.
			uint32_t Drain();

			uint32_t PendingCount() const { return mPendingCount; }

			// --- Pure helpers (exposed for tests) ----------------------------------------------------------------

			// observe -> Query, everything else -> Command.
			static Dia::DebugServer::SimKind KindFor(const Dia::Editor::EditorActionEntry& entry);

			// The DiaAPI JSON envelope (same rule as Dia::API::ExecuteCommandJson): an object result with an
			// "error" member gives {success:false, error}; anything else gives {success:true, data}.
			static Json::Value MakeEnvelope(const Json::Value& result);

			// Envelope -> deferred reply. success: status Ok, json = data (an object; non-object data becomes {}),
			// TooLarge if it does not fit kSimPayloadBytes. failure: status HandlerFailed.
			static void EnvelopeToReply(uint32_t requestId, const Json::Value& envelope, Dia::DebugServer::SimReplyEvent& out);

		private:
			const Dia::Editor::EditorActionEntry* FindEntry(uint32_t nameCrc) const;
			void Answer(const Dia::DebugServer::SimRequestEvent& request);
			uint64_t ComputeSignature() const;

			uint64_t mAnnouncedSignature = 0;   // signature of the set last announced (valid when mHasSignature)
			bool     mHasSignature       = false;

			Dia::DebugServer::DebugServer&     mServer;
			Dia::Editor::EditorActionRegistry* mRegistry;

			// Ring of pending requests (~16 KB each, heap).
			std::unique_ptr<Dia::DebugServer::SimRequestEvent[]> mPending;
			uint32_t mPendingHead  = 0;
			uint32_t mPendingCount = 0;

			std::unique_ptr<Dia::DebugServer::SimReplyEvent> mReply;   // reused reply buffer (~16 KB, heap)
		};
	}
}
