////////////////////////////////////////////////////////////////////////////////
// Filename: RenderPipelineReloader.h
//
// Watches a <game>.renderpipeline.json (DiaCore FileWatcher, polled) and re-runs the all-or-nothing
// RenderPipeline::LoadFromFile when it changes. A bad edit logs and keeps the previous pipeline.
// Kept beside RenderPipeline (not inside it) because RenderPipeline is copied internally while the
// watcher is not. Ping-pong targets and programs live in PostPassRunner and are untouched by a
// reload (they only follow size changes), so a reload allocates no GPU resources.
//
// No bgfx types (RB-006). Poll() from a per-frame call (Canvas3D::SubmitScenePresent).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaCore/FilePath/FileWatcher.h>
#include <cstddef>
#include <string>

namespace Dia
{
    namespace Bgfx3D
    {
        class RenderPipelineReloader
        {
        public:
            RenderPipelineReloader() = default;
            RenderPipelineReloader(const RenderPipelineReloader&) = delete;
            RenderPipelineReloader& operator=(const RenderPipelineReloader&) = delete;

            // Loads `path` into `pipeline` (borrowed; must outlive this) and starts watching it.
            // False when the initial load fails (the pipeline is unchanged; the file is still watched
            // so fixing it loads it).
            bool Watch(RenderPipeline& pipeline, const char* path);

            // Stops watching.
            void Stop();

            // Per-frame poll. Calls HandleChange when the file's modification time changed.
            void Poll();

            // The watcher callback, callable directly (tests). Deleted logs and keeps the pipeline;
            // otherwise reloads. True when the pipeline was swapped.
            bool HandleChange(Dia::Core::FileWatchEvent event);

            size_t WatchCount() const { return mWatcher.GetWatchCount(); }
            size_t ReloadCount() const { return mReloads; }
            size_t FailedReloadCount() const { return mFailedReloads; }

        private:
            Dia::Core::FileWatcher mWatcher;
            RenderPipeline* mPipeline = nullptr;
            std::string mPath;
            size_t mReloads = 0;
            size_t mFailedReloads = 0;
        };
    } // namespace Bgfx3D
} // namespace Dia
