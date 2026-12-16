#pragma once

#include <DiaAsset/IAssetTypeHandler.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaGraphics/Assets/ITexture.h>
#include <DiaCore/Threading/FrameRetireQueue.h>
#include <DiaThreading/JobSystem.h>

#include <memory>
#include <mutex>
#include <shared_mutex>
#include <vector>
#include <unordered_map>

namespace Dia
{
	namespace Bgfx { class BgfxTextureHandle; }
}

namespace Dia
{
	namespace AssetRuntime
	{
		struct PendingUpload;

		// Async texture loader. Worker thread decodes image bytes; Tick() (render thread)
		// uploads the decoded pixels to bgfx and fires callbacks.
		//
		// Thread contract:
		//   Load()       — any thread
		//   Unload()     — any thread (destruction deferred to render thread)
		//   Tick()       — render thread only
		//   Shutdown()   — render thread only
		//   LookupTexture() — any thread
		//
		// Callbacks (OnLoadComplete/OnLoadFailed) fire on the render thread during Tick().
		// Callbacks must NOT re-enter Load/Unload for the same assetId.
		class TextureHandler : public Dia::AssetRuntime::IAssetTypeHandler
		{
		public:
			TextureHandler();
			~TextureHandler();

			void SetJobSystem(Dia::Core::JobSystem* jobSystem);

			Dia::Graphics::ITexture* LookupTexture(const Dia::Core::StringCRC& assetId) const;

			unsigned int GetLoadedCount() const;

			virtual void Load(const Dia::Core::StringCRC& assetId,
			                  const Dia::Core::Containers::String512& resolvedPath,
			                  Dia::AssetRuntime::IAssetLoadCallback* callback) override;

			// Overload with explicit bgfx texture flags.
			// Use kFlagSRGB for albedo/baseColor textures; 0 for linear data (normal maps, ORM).
			void Load(const Dia::Core::StringCRC& assetId,
			          const Dia::Core::Containers::String512& resolvedPath,
			          Dia::AssetRuntime::IAssetLoadCallback* callback,
			          uint64_t bgfxFlags);

			// Pass as bgfxFlags for sRGB-encoded source textures (albedo / baseColor).
			// Value equals BGFX_TEXTURE_SRGB without requiring bgfx/bgfx.h in callers.
			static constexpr uint64_t kFlagSRGB = UINT64_C(0x0000001000000000);

			virtual void Unload(const Dia::Core::StringCRC& assetId) override;

			// Drains decoded images -> bgfx GPU upload + processes deferred deletions.
			// Must be called on the render thread each frame.
			void Tick();

			// Render-frame retirement (see Dia::Core::FrameRetireQueue). The render module installs a
			// source returning the write count of each frame stream it draws from, and calls
			// DrainRetired(channel, count-read-before-fetch) each frame. Unloaded textures are freed only
			// once the renderer holds a frame published after the unload. Without a source (no render
			// module in the host) Unload frees the texture straight away, as before.
			void SetFrameSequenceSource(Dia::Core::FrameRetireQueue::SequenceSource source);
			void DrainRetired(unsigned channel, uint64_t heldSequenceLowerBound);

			// Textures unloaded but not yet freed.
			size_t GetRetiredCount() const;

			// Drain all pending work and destroy remaining textures.
			// Must be called on the render thread before bgfx shutdown.
			void Shutdown();

		private:
			void UnloadAll();

			mutable std::shared_mutex mMutex;
			std::unordered_map<unsigned int, Dia::Bgfx::BgfxTextureHandle*> mAssetIdToTexture;

			std::mutex mPendingUploadsMutex;
			std::vector<std::shared_ptr<PendingUpload>> mPendingUploads;

			Dia::Core::FrameRetireQueue mRetired;

			Dia::Core::JobSystem* mJobSystem = nullptr;
		};
	}
}
