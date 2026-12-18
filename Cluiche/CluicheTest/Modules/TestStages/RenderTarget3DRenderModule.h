#pragma once
#include <DiaApplicationFlow/RenderModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaStreams/StreamWriter.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaGraphics/Interface/ICanvas.h>
#include "Modules/TestStages/RenderTarget3DResult.h"
#include <DiaBgfx3D/HeightfieldMesh.h>
#include <DiaBgfx3D/InstancedMeshRenderer.h>
#include <DiaBgfx3D/PostProcessStack.h>
#include <DiaBgfx3D/SpriteAtlas.h>
#include <DiaBgfx3D/SpriteInstanceRenderer.h>
#include <cstdint>
#include <vector>

namespace Dia { namespace Bgfx { class RenderTarget; class BgfxTextureHandle; } }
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
        PassBase, PassOn, PassHalf, PassOff, AmbientRef, Sprites, Heightfield, PostStack, Instanced, Done
    };

    struct Rgba { uint8_t r = 0, g = 0, b = 0, a = 0; };

    // Instanced Sprites (Feature B) GPU scenes, run after the pass phases. Each scene configures the sprite
    // sets and style, settles, reads the scene target back and records named probes for the pytest.
    enum class SprScene : uint32_t { A, B1, B2, C, D, E1, E2, G, H, I, J, Count };
    struct SprProbe { char name[32]; int x; int y; Rgba c; };

    void   FinishRun();
    bool   BeginSprites();
    void   ConfigureSpriteScene(SprScene s);
    void   EvaluateSpriteScene(SprScene s);
    void   DrawSprites();
    void   AddProbe(const char* name, int x, int y);
    void   AddProbeFrom(const std::vector<uint8_t>& buf, const char* name, int x, int y);

    // Post-Process Stack (Feature D) as the first real consumer: the heightfield scene is composited by
    // PostProcessStack::Draw into a second render target (Canvas3D::SetPostOutputTarget, view 9) which is
    // read back next to the plain scene target. Scenes: a identity, b silhouettes, c sky + silhouettes
    // (horizon camera), d haze, e vignette.
    // f: a code-side IPostPass after the composite (the pipeline file lists post/stack, enabled), g: the file's
    // post/stack pass disabled -> the stage skips the stack and presents the plain scene.
    enum class PsScene : unsigned { A, B, C, D, E, F, G, Count };
    struct PostProbePass : Dia::Bgfx3D::IPostPass
    {
        void Draw(const Dia::Bgfx3D::PostInputs& in) override
        {
            ++calls;
            if (in.viewId == Dia::Bgfx3D::kPostCompositeViewId && in.colourTextureIdx != UINT16_MAX && in.depthTextureIdx != UINT16_MAX && in.camera != nullptr)
                ++validCalls;
        }
        uint32_t calls = 0, validCalls = 0;
    };
    bool   BeginPostStack();
    void   DrawPostStack();
    void   ConfigurePostScene(PsScene s);
    void   EvaluatePostScene(PsScene s);
    bool   PostStackHorizon() const { return mPsScene == static_cast<unsigned>(PsScene::C); }

    // Instanced Meshes (Feature G), run after the post stack scenes. Every scene is one capture: the sim half draws the
    // reference cube (normal MeshRenderer path) when asked, the instanced renderer draws its sets with the lighting
    // Canvas3D built for the frame, both into the scene target. Numbers go to the probes file ("instanced").
    // P1 = the stage's cube (scale 2 at the origin), P2 = an off-centre rotated one.
    enum class MiScene : unsigned { P1Ref, P1Inst, P1Moved, P2Ref, P2Inst, Y0, Y45, Y90, Tint, Many, LayerHidden, LayerFront, LayerUnknown, Count };
    bool   BeginInstanced();
    void   DrawInstanced();
    void   ConfigureInstancedScene(MiScene s);
    void   EvaluateInstancedScene(MiScene s);
    void   SetMiSim(bool cube, float x, float y, float scale, float yaw);
    void   SetMiInstances(const Dia::Bgfx3D::MeshInstance* inst, uint32_t count);

    // Heightfield Mesh (Feature E task 2): a procedural height texture, 3 x 3 chunks, default flat-lit material.
    bool   BeginHeightfield();
    void   DrawHeightfield();
    void   EvaluateHeightfield();
    void   EvaluateHorizon(bool skirtOn);
    void   SetSprites(Dia::Bgfx3D::SpriteLayer layer, const Dia::Bgfx3D::SpriteInstance* inst, unsigned count);
    float  Ppu(float distance) const;
    Dia::Bgfx3D::SpriteInstance MakeSprite(float screenX, float footScreenY, float z, float sizePx, uint16_t cell,
                                           uint16_t flags, uint32_t primary, uint32_t secondary, uint32_t accent) const;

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

    Dia::Bgfx3D::SpriteInstanceRenderer mSprites;
    Dia::Bgfx3D::SpriteAtlas            mAtlas;
    Dia::Bgfx3D::SpriteStyle            mSprStyle;
    Dia::Bgfx3D::SwayParams             mSprSway;
    bool                            mSpritesReady = false;
    bool                            mLayersSwapped = false;
    bool                            mDecalSwapped = false;  // decal and cutout layers swapped (cutout "terrain" drawn first)
    bool                            mSprTopDown = false;    // ground scenes G/H/I: top-down camera instead of the fixed one
    float                           mSprTiltDeg = 0.0f;     // tilt of the top-down camera off vertical (a gentle slope)
    uint32_t                        mGWidthPx = 0, mGHeightPx = 0, mGSquareWidthPx = 0, mGSquareHeightPx = 0, mGExpectedPx = 0;
    unsigned                        mSprIndex = 0;      // SprScene being run
    unsigned                        mSprStage = 0;      // 0 = configure + settle, 1 = wait for the read
    float                           mSprTime = 0.0f;
    std::vector<SprProbe>           mProbes;
    std::vector<uint8_t>            mRoiB1, mRoiE1R, mRoiE1X;  // ROI snapshots kept between scenes
    uint32_t                        mADrawCalls = 0, mAInstances = 0, mCDrawCalls = 0, mCInstances = 0, mJDrawCalls = 0, mJInstances = 0;
    uint32_t                        mSilhouetteMismatch = 0xFFFFFFFFu, mRigidMaxDelta = 0xFFFFFFFFu, mFlexDiffPixels = 0;
    Dia::Bgfx3D::HeightfieldMesh        mHf;
    Dia::Bgfx::BgfxTextureHandle*       mHfTexture = nullptr;   // owned
    std::vector<float>                  mHfHeights;             // CPU copy of the height texture (HeightAt twin)
    uint32_t                            mHfTexW = 0, mHfTexH = 0;
    bool                                mHfReady = false;
    unsigned                            mHfStage = 0;           // 0 = settle, 1 = wait for the read
    unsigned                            mHfScene = 0;           // 0 = default camera, 1 = horizon with skirt, 2 = horizon without skirt
    int                                 mHfHorizonY = 0;        // screen row of the horizon line (horizon camera)
    int                                 mHfSkirtEdgeY = 0;      // screen row of the skirt's far edge
    // Results (written to the probes file for the pytest).
    uint32_t mHfChunks = 0, mHfDrawn = 0, mHfInteriorPoints = 0, mHfInteriorClear = 0;
    uint32_t mHfHorizonProbes[2] = {}, mHfHorizonClear[2] = {};   // [0] skirt on, [1] skirt off: probed pixels below the skirt edge / of them clear
    uint32_t mHfBorderPairs = 0, mHfBorderClear = 0, mHfBorderMaxDiff = 0, mHfInteriorPairs = 0, mHfInteriorMaxDiff = 0;
    Dia::Bgfx3D::PostProcessStack       mPostStack;
    Dia::Bgfx::RenderTarget*            mPostTarget = nullptr;  // owned: where the composite (view 9) lands
    std::vector<uint8_t>                mPostReadBuf;           // read-back of mPostTarget (mReadBuf holds the plain scene)
    uint32_t                            mPostTicket = 0;
    bool                                mPsReady = false;
    unsigned                            mPsScene = 0;
    PostProbePass                       mPsPass;
    Dia::Observation::Metric::Gauge*    mPostMs = nullptr;     // bgfx.post_ms (registry-owned)
    bool                                mPsCaptured = false;
    uint32_t mPsPassCallsF = 0, mPsPassValidF = 0, mPsIdentityFSamples = 0, mPsIdentityFMaxDelta = 0xFFFFFFFFu;
    uint32_t mPsPassCallsG = 0, mPsStackEnabledF = 0, mPsStackEnabledG = 1, mPsPostMsSamples = 0;
    double   mPsPostMsMax = 0.0, mPsPostMsSum = 0.0;
    unsigned                            mPsStage = 0;           // 0 = configure + settle, 1 = wait for both reads
    uint32_t mPsIdentitySamples = 0, mPsIdentityMaxDelta = 0xFFFFFFFFu;
    uint32_t mPsFlatSamples = 0, mPsInkFlat = 0xFFFFFFFFu, mPsInkTotal = 0;
    uint32_t mPsBandSamples = 0, mPsInkBand = 0;
    Dia::Bgfx3D::InstancedMeshRenderer  mMi;
    bool                                mMiReady = false;
    unsigned                            mMiScene = 0;
    unsigned                            mMiStage = 0;           // 0 = configure + settle, 1 = wait for the read
    uint32_t                            mMiLastDraws = 0, mMiLastInstances = 0;   // counters of the latest Draw (every tick)
    Dia::Observation::Metric::Gauge*    mMiGaugeDrawn = nullptr;   // bgfx.mesh_instances_drawn (registry-owned)
    Dia::Observation::Metric::Gauge*    mMiGaugeDraws = nullptr;   // bgfx.mesh_instance_draws (registry-owned)
    std::vector<uint8_t>                mMiRef1, mMiRef2, mMiY0;   // snapshots kept between scenes
    Rgba                                mMiRefClear;
    // Results (written to the probes file for the pytest).
    uint32_t mMiCalls[static_cast<unsigned>(MiScene::Count)] = {}, mMiInstancesDrawn[static_cast<unsigned>(MiScene::Count)] = {};
    uint32_t mMiGaugeInstances[static_cast<unsigned>(MiScene::Count)] = {}, mMiGaugeDrawCalls[static_cast<unsigned>(MiScene::Count)] = {};
    uint32_t mMiCovered[5] = {}, mMiMismatch[5] = {}, mMiMaxDelta[5] = {};   // P1Inst, P1Moved, P2Inst, Y90 vs Y0, [4] unused
    uint32_t mMiDiffPixels[3] = {};                                          // LayerHidden / LayerFront vs P1Ref, [2] unused
    int      mMiBox[4][8] = {};                                              // P1Inst, Y0, Y45, Y90: measured L R T B, expected L R T B
    uint32_t mMiManyCentres = 0, mMiManyCovered = 0, mMiManyGaps = 0, mMiManyGapsClear = 0, mMiUnknownCovered = 0xFFFFFFFFu;
    RenderTarget3DResult            mResult;
};

} // namespace CluicheTest
