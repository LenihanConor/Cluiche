////////////////////////////////////////////////////////////////////////////////
// Filename: RenderPipelineReloader.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/RenderPipelineReloader.h"

#include <DiaObservation/Log/DiaLog.h>

namespace Dia
{
    namespace Bgfx3D
    {
        bool RenderPipelineReloader::Watch(RenderPipeline& pipeline, const char* path)
        {
            Stop();
            if (path == nullptr || path[0] == '\0')
            {
                DIA_LOG_ERROR("DiaBgfx3D", "RenderPipelineReloader: no path to watch");
                return false;
            }
            mPipeline = &pipeline;
            mPath = path;
            mWatcher.Start();
            mWatcher.Watch(mPath.c_str(), [this](const char*, Dia::Core::FileWatchEvent event) { HandleChange(event); });
            return mPipeline->LoadFromFile(mPath.c_str());
        }

        void RenderPipelineReloader::Stop()
        {
            mWatcher.Stop();
            mPipeline = nullptr;
            mPath.clear();
        }

        void RenderPipelineReloader::Poll()
        {
            if (mPipeline != nullptr)
                mWatcher.Update();
        }

        bool RenderPipelineReloader::HandleChange(Dia::Core::FileWatchEvent event)
        {
            if (mPipeline == nullptr)
                return false;
            if (event == Dia::Core::FileWatchEvent::Deleted)
            {
                DIA_LOG_WARNING("DiaBgfx3D", "RenderPipelineReloader: '%s' was deleted; keeping the current pipeline", mPath.c_str());
                return false;
            }
            if (mPipeline->LoadFromFile(mPath.c_str()))
            {
                ++mReloads;
                DIA_LOG_INFO("DiaBgfx3D", "RenderPipelineReloader: reloaded '%s'", mPath.c_str());
                return true;
            }
            ++mFailedReloads;
            return false;
        }
    } // namespace Bgfx3D
} // namespace Dia
