#pragma once
#include <DiaApplicationFlow/RenderModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaStreams/StreamWriter.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaGraphics/Interface/ICanvas.h>
#include "Modules/TestStages/RenderTarget3DResult.h"
#include <cstdint>
#include <vector>

namespace Dia { namespace Bgfx { class RenderTarget; } }
namespace Dia { namespace Bgfx3D { class Canvas3D; } }

namespace CluicheTest {

// Render-thread half of RenderTarget3DTestStage. bgfx resources may only be touched on the render
// thread, so the scene target is created, handed to Canvas3D, resized, read back and captured here.
// Runs before RenderModule each tick (declared as its dependency), so every state change takes
// effect in the frame RenderModule submits right after.
class RenderTarget3DRenderModule : public Dia::ApplicationFlow::RenderModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kRender;
    static constexpr const char* kDescription = "Drives the Canvas3D scene render target for RenderTarget3DTestStage (create, present, read back, resize, capture)";
    explicit RenderTarget3DRenderModule(const Dia::Core::StringCRC& instanceId);
    ~RenderTarget3DRenderModule() override;

    // Probe geometry shared with the stage and the pytest (pixels from the canvas centre / right edge).
    static constexpr int kMeshProbeDx  = 100;  // mesh-only pixel: centre + (100, 0)
    static constexpr int kClearProbeDx = 40;   // clear pixel: (width - 40, height / 2)

protected:
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::RenderTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;

private:
    enum class Phase : uint32_t
    {
        WaitCanvas, SettlePresent, ReadA, SettleNoPresent, ReadB, Resizing, SettleAfter, ReadC,
        PassBase, PassOn, PassHalf, PassOff, Done
    };

    struct Rgba { uint8_t r = 0, g = 0, b = 0, a = 0; };

    Rgba   Pixel(const std::vector<uint8_t>& buf, int x, int y) const;
    bool   Near(const Rgba& a, const Rgba& b, int tol) const;
    void   WriteProbes() const;
    void   Publish();
    void   Teardown();

    Dia::ApplicationFlow::StreamWriter<RenderTarget3DResult>                mResultOutput{this, "RenderTarget3DResult"};
    Dia::ApplicationFlow::ServiceStreamReader<Dia::Graphics::ICanvas>       mCanvasService{this, "KernelCanvas"};

    Dia::Bgfx3D::Canvas3D*          mCanvas3D = nullptr;
    Dia::Bgfx::RenderTarget*        mTarget = nullptr;   // owned (heap, header keeps bgfx out)
    Phase                           mPhase = Phase::WaitCanvas;
    unsigned                        mPhaseTicks = 0;
    uint32_t                        mTicket = 0;
    std::vector<uint8_t>            mReadBuf;
    uint16_t                        mStartW = 0, mStartH = 0;
    uint64_t                        mStartBytes = 0;
    unsigned                        mResizeIdx = 0;
    bool                            mResizeApplied = false;
    bool                            mPassCaptured = false;
    Rgba                            mMeshA, mClearA, mMeshB, mClearB, mMeshC, mClearC;
    uint64_t                        mBytesAtSize[2] = { 0, 0 };
    RenderTarget3DResult            mResult;
};

} // namespace CluicheTest
