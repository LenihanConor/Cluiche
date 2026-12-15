#pragma once

#include <DiaApplicationFlow/MainModule.h>
#include <DiaApplicationFlow/ModuleRefV2.h>

#include "EditorGateway.h"

#include <cstdint>
#include <memory>

namespace Dia { namespace DebugServer { class DebugServer; } }

namespace Cluiche
{
	namespace Editor
	{
		class EditorActionModule;
		class EditorModelModule;

		// Hosts a DiaDebugServer inside the editor so an outside process (Python DiaClient) can call editor actions
		// over the games' wire protocol (EAU-001). The editor's counterpart to the games' DebugServerHostModule.
		//
		// Inert unless --automation is on the command line (EAU-002): no DebugServer is created and no socket opened.
		// Port: module config "port" (default 9003), overridden by --gateway-port=<n> (EAU-005). Bind is 127.0.0.1.
		// Editor actions take the deferred path (EAU-004, see EditorGateway); every other DiaAPI command stays on
		// DebugServer's DiaAPI fallback.
		//
		// Placed in editor.diaapp on EditorPU after EditorActionModule and PluginLoaderModule.
		class EditorGatewayModule : public Dia::ApplicationFlow::MainModule
		{
		public:
			static const Dia::Core::StringCRC kTypeId;
			static const uint16_t             kDefaultPort = 9003;
			static const char* const          kGameName;
			static const char* const          kEditorBuild;

			explicit EditorGatewayModule(const Dia::Core::StringCRC& instanceId);
			~EditorGatewayModule() override;

			void OnConfigure(const char* configJson) override;

			bool     IsActive() const { return mActive; }
			// Active and the socket is actually listening.
			bool     IsListening() const;
			uint16_t GetPort() const  { return mPort; }

			// Null unless active. For the sibling modules of this feature (announce tracking, automation service).
			Dia::DebugServer::DebugServer* GetServer()  { return mServer.get(); }
			EditorGateway*                 GetGateway() { return mGateway.get(); }

		protected:
			Dia::ApplicationFlow::StartResult DoStart() override;
			void                              DoUpdate(const Dia::SimTime::MainTimeContext& ctx) override;
			Dia::ApplicationFlow::StopResult  DoStop() override;

		private:
			// Reads --automation / --gateway-port= from the process command line (GetCommandLineW).
			static GatewayOptions ReadProcessOptions();

			Dia::ApplicationFlow::ModuleRef<EditorActionModule> mActionModuleRef;
			Dia::ApplicationFlow::ModuleRef<EditorModelModule>  mModelRef;

			std::unique_ptr<Dia::DebugServer::DebugServer> mServer;
			std::unique_ptr<EditorGateway>                 mGateway;

			uint16_t mPort   = kDefaultPort;
			bool     mActive = false;
		};
	}
}
