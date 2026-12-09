#include <DraoiHexWorldView/HexWorldView.h>

#include <DiaCore/Core/Assert.h>
#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace Draoi
{
namespace HexWorld
{

using Dia::CellLayers::CellLayerDesc;
using Dia::CellLayers::CellRegisterResult;
using Dia::CellLayers::CellValueKind;
using Dia::Core::StringCRC;
using Dia::Maths::Vector2D;

// Every public entry point asserts it runs on the thread that constructed the view (Debug only).
#define HEXWORLDVIEW_ASSERT_OWNER() DIA_ASSERT(IsOwnerThread(), "HexWorldView called off its owner thread")

namespace
{
const float kFrameDt = 1.0f / 60.0f;
const float kFitMargin = 0.1f;

// Result sink for the flush update that releases the uploader's CellField layers (nothing is registered, so nothing is drawn).
struct NullDebugDraw : public Dia::Core::IDebugDraw
{
    Vector2D mouse;
    void RequestDraw(const Vector2D&, float, Dia::Core::RGBA, Dia::Core::RGBA) override {}
    void RequestDraw(const Vector2D&, const Vector2D&, Dia::Core::RGBA) override {}
    void RequestDrawPoint(const Vector2D&, Dia::Core::RGBA) override {}
    void RequestDrawRect(const Vector2D&, const Vector2D&, Dia::Core::RGBA, Dia::Core::RGBA) override {}
    void RequestDrawArc(const Vector2D&, float, float, float, Dia::Core::RGBA) override {}
    void RequestDrawRay(const Vector2D&, const Vector2D&, float, Dia::Core::RGBA) override {}
    void RequestDraw(const Vector2D&, const Vector2D&, const Vector2D&, Dia::Core::RGBA, Dia::Core::RGBA) override {}
    void RequestDrawText(const Vector2D&, const char*, float, Dia::Core::RGBA) override {}
    void RequestDrawLine3D(const Dia::Maths::Vector3D&, const Dia::Maths::Vector3D&, Dia::Core::RGBA) override {}
    void RequestDrawRay3D(const Dia::Maths::Vector3D&, const Dia::Maths::Vector3D&, float, Dia::Core::RGBA) override {}
    void RequestDrawBox3D(const Dia::Maths::Vector3D&, const Dia::Maths::Vector3D&, Dia::Core::RGBA) override {}
    void RequestDrawSphere3D(const Dia::Maths::Vector3D&, float, Dia::Core::RGBA) override {}
    void RequestDrawArrow3D(const Dia::Maths::Vector3D&, const Dia::Maths::Vector3D&, float, float, Dia::Core::RGBA) override {}
    void RequestDrawCellField(const Dia::Core::CellFieldDrawRequest&) override {}
    uint32_t DroppedCount() const override { return 0; }
    const Vector2D& GetMousePixel() const override { return mouse; }
};

bool SameDims(GridDimensions a, GridDimensions b) { return a.width == b.width && a.height == b.height; }

bool EqualsNoCase(const char* a, const char* b)
{
    while (*a != '\0' && *b != '\0')
    {
        if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b))) { return false; }
        ++a;
        ++b;
    }
    return *a == *b;
}
} // namespace

void HexWorldView::LayerBinding::Read(float* out, uint32_t count)
{
    const GridDimensions d = offer->Dimensions();
    if (static_cast<uint32_t>(d.width) * static_cast<uint32_t>(d.height) != count)
    {
        for (uint32_t i = 0; i < count; ++i) { out[i] = 0.0f; } // grid and offer disagree for a frame: show nothing, never overrun
        return;
    }
    const FieldOffer f = offer->OfferAt(offerIndex);
    f.read(f.ctx, out, count);
}

uint64_t HexWorldView::LayerBinding::Version()
{
    const FieldOffer f = offer->OfferAt(offerIndex);
    return f.version(f.ctx);
}

HexWorldView::HexWorldView(const Deps& deps)
    : mDeps(deps)
    , mOwner(std::this_thread::get_id())
    , mGrid(deps.sharedGrid ? *deps.sharedGrid : mOwnGrid)
{
    mGrid.SetDriven(true); // this view choreographs size changes (unregister, flush, rebuild, re-register)
    if (!mGrid || !SameDims(mGrid->Dimensions(), TargetDims()))
    {
        mGrid.emplace(TargetDims());
    }

    // Only layers the config resolved are bound; an offer not in the config is never registered.
    for (const HexWorldViewLayer& l : mDeps.config.layers)
    {
        if (l.sourceIndex >= mDeps.sources.size() || mDeps.sources[l.sourceIndex].offer == nullptr ||
            l.offerIndex >= mDeps.sources[l.sourceIndex].offer->OfferCount())
        {
            DIA_LOG_ERROR("HWV", "HexWorldView: layer '%s' points at a missing offer, skipped", l.id.c_str());
            continue;
        }
        mLayers.push_back(l);
    }
    mBindings.resize(mLayers.size());
    for (size_t i = 0; i < mLayers.size(); ++i)
    {
        mBindings[i].view = this;
        mBindings[i].offer = mDeps.sources[mLayers[i].sourceIndex].offer;
        mBindings[i].offerIndex = mLayers[i].offerIndex;
        mBindings[i].crc = StringCRC(mLayers[i].id.c_str());
    }
    mDefaultLayer = DefaultLayerIndex();
}

HexWorldView::~HexWorldView()
{
    Teardown();
    mGrid.SetDriven(false); // the owner resumes keeping the shared grid in step
}

GridDimensions HexWorldView::TargetDims() const
{
    for (const HexWorldOfferSource& s : mDeps.sources)
    {
        if (s.offer != nullptr) { return s.offer->Dimensions(); }
    }
    return GridDimensions{ 1, 1 };
}

int HexWorldView::FindLayerByCrc(StringCRC crc) const
{
    for (size_t i = 0; i < mBindings.size(); ++i)
    {
        if (mBindings[i].crc == crc) { return static_cast<int>(i); }
    }
    return -1;
}

int HexWorldView::DefaultLayerIndex() const
{
    if (!mDeps.defaultLayerId.empty())
    {
        const int i = FindLayerByCrc(StringCRC(mDeps.defaultLayerId.c_str()));
        if (i >= 0) { return i; }
    }
    return 0;
}

bool HexWorldView::LayerReady(int layerIndex, const char** reason) const
{
    const Availability a = mBindings[layerIndex].offer->GetAvailability();
    if (reason != nullptr) { *reason = a.ready ? "" : (a.reason != nullptr ? a.reason : ""); }
    return a.ready;
}

bool HexWorldView::RegisterLayers()
{
    if (mDeps.registry == nullptr) { return false; }
    for (size_t i = 0; i < mLayers.size(); ++i)
    {
        const HexWorldViewLayer& l = mLayers[i];
        CellLayerDesc d;
        d.id = mBindings[i].crc;
        d.schemaKey = mBindings[i].crc; // the offer id; sidecar keys are a later task
        d.group.Append(l.group.c_str());
        d.kind = l.kind == FieldKind::Categorical ? CellValueKind::Category : CellValueKind::Float;
        d.grid = &mGrid->Desc();
        d.read = fastdelegate::MakeDelegate(&mBindings[i], &LayerBinding::Read);
        d.version = fastdelegate::MakeDelegate(&mBindings[i], &LayerBinding::Version);
        const CellRegisterResult r = mDeps.registry->Register(d);
        if (r != CellRegisterResult::Ok)
        {
            DIA_LOG_ERROR("HWV", "HexWorldView: registering layer '%s' failed (%d)", l.id.c_str(), static_cast<int>(r));
            UnregisterLayers();
            return false;
        }
    }
    mLayersRegistered = true;
    return true;
}

void HexWorldView::UnregisterLayers()
{
    if (mDeps.registry == nullptr) { return; }
    // Unregister is a no-op for ids that were never registered (partial failure path).
    for (const LayerBinding& b : mBindings) { mDeps.registry->Unregister(b.crc); }
    mLayersRegistered = false;
}

bool HexWorldView::Build()
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (mDomain) { return true; }
    if (mDeps.registry == nullptr || mDeps.cellField == nullptr)
    {
        DIA_LOG_ERROR("HWV", "HexWorldView: CellLayerRegistry or CellFieldRegistry unavailable");
        return false;
    }
    if (mLayers.empty())
    {
        DIA_LOG_ERROR("HWV", "HexWorldView: no layers resolved from the view config, nothing to show");
        return false;
    }
    if (!RegisterLayers())
    {
        return false;
    }

    mUploader = Dia::Core::MakeUnique<Dia::CellLayers::LayerUploader>(*mDeps.cellField, mDeps.schema);
    mDomain = Dia::Core::MakeUnique<Dia::CellLayers::CellLayerViewerDomain>(*mDeps.registry, *mUploader, mDeps.schema,
        Dia::CellLayers::CellLayerViewerDomain::ViewFn(fastdelegate::MakeDelegate(this, &HexWorldView::PickerView)));
    mDomain->SetBase(mBindings[mDefaultLayer].crc);

    if (mDeps.registrar != nullptr)
    {
        mCommandsRegistered = mDomain->RegisterCommands(*mDeps.registrar);
        if (!mCommandsRegistered)
        {
            DIA_LOG_ERROR("HWV", "HexWorldView: sim-hosted viewer command registration failed");
        }
    }
    else
    {
        DIA_LOG_WARNING("HWV", "HexWorldView: no command registrar - cells.* commands not served");
    }

    mNeedFit = true;
    mSeenUploads = 0;
    mUploadFrames = 0;
    DIA_LOG_INFO("HWV", "HexWorldView: built (%u layers, %u grids)", mDeps.registry->LayerCount(), mDeps.registry->GridCount());
    return true;
}

void HexWorldView::Teardown()
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (mDomain && mCommandsRegistered && mDeps.registrar != nullptr)
    {
        mDomain->UnregisterCommands(*mDeps.registrar); // handlers capture the domain
    }
    mCommandsRegistered = false;

    if (mDeps.registry != nullptr && mLayersRegistered)
    {
        UnregisterLayers();
    }

    mDomain.Reset();
    mUploader.Reset(); // releases the CellField layers it holds

    if (mCameraSaved && mDeps.setCamera) { mDeps.setCamera(mSavedX, mSavedY, mSavedZoom); }
    mCameraSaved = false;
}

void HexWorldView::OnSizeChanged()
{
    HEXWORLDVIEW_ASSERT_OWNER();
    const GridDimensions target = TargetDims();
    if (SameDims(target, mGrid->Dimensions())) { return; }

    const StringCRC base = mDomain ? mDomain->ActiveBase() : StringCRC::kZero;
    if (mDomain)
    {
        // Unregister, then run one empty-state viewer update so the uploader drops the CellField layers sized for the old grid.
        UnregisterLayers();
        NullDebugDraw sink;
        mDomain->Update(sink);
    }
    mGrid.emplace(target); // in place: same desc address, so the registry's selection entry is reused
    ++mGridGeneration;
    mNeedFit = true;

    if (mDomain)
    {
        if (!RegisterLayers())
        {
            DIA_LOG_ERROR("HWV", "HexWorldView: re-registering layers after a size change failed");
            return;
        }
        if (base != StringCRC::kZero) { mDomain->SetBase(base); }
        DIA_LOG_INFO("HWV", "HexWorldView: grid rebuilt for %dx%d", target.width, target.height);
    }
}

Dia::CellLayers::CellPickerView HexWorldView::PickerView() const
{
    Dia::CellLayers::CellPickerView v;
    if (mDeps.windowSize)
    {
        const Vector2D win = mDeps.windowSize();
        v.viewportWidth = win.x;
        v.viewportHeight = win.y;
    }
    v.cameraX = mCamera.State().centreX;
    v.cameraY = mCamera.State().centreY;
    v.zoom = mCamera.State().zoom;
    return v;
}

void HexWorldView::FitCamera()
{
    if (!mDeps.windowSize || !mGrid) { return; }
    const Vector2D win = mDeps.windowSize();
    if (win.x <= 1.0f || win.y <= 1.0f) { return; } // window size not known yet: retry next frame
    mCamera.FitToGrid(win.x, win.y, mGrid->BoundsMin(), mGrid->BoundsMax(), kFitMargin);
    mFitW = win.x;
    mFitH = win.y;
    mNeedFit = false;
}

void HexWorldView::CheckAvailability()
{
    if (!mDomain) { return; }
    const int active = FindLayerByCrc(mDomain->ActiveBase());
    if (active < 0 || LayerReady(active, nullptr)) { return; }
    if (active == mDefaultLayer) { return; } // nothing to fall back to
    const char* reason = "";
    LayerReady(active, &reason);
    mDomain->SetBase(mBindings[mDefaultLayer].crc); // does not switch back on its own when the sim recovers
    ++mFallbacks;
    DIA_LOG_WARNING("HWV", "HexWorldView: layer '%s' unavailable (%s), fell back to '%s'",
        mLayers[active].id.c_str(), reason, mLayers[mDefaultLayer].id.c_str());
}

bool HexWorldView::SetLayer(const char* id)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (!mDomain || id == nullptr) { return false; }
    const int i = FindLayerByCrc(StringCRC(id));
    if (i < 0 || !LayerReady(i, nullptr)) { return false; }
    return mDomain->SetBase(mBindings[i].crc);
}

bool HexWorldView::OnHotkey(const char* key)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (key == nullptr || key[0] == '\0') { return false; }
    for (const HexWorldViewLayer& l : mLayers)
    {
        if (!l.hotkey.empty() && EqualsNoCase(l.hotkey.c_str(), key)) { return SetLayer(l.id.c_str()); }
    }
    return false;
}

const char* HexWorldView::ActiveLayer() const
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (!mDomain) { return ""; }
    const int i = FindLayerByCrc(mDomain->ActiveBase());
    return i >= 0 ? mLayers[i].id.c_str() : "";
}

void HexWorldView::ListLayers(const std::function<void(const LayerInfo&)>& fn) const
{
    HEXWORLDVIEW_ASSERT_OWNER();
    const int active = mDomain ? FindLayerByCrc(mDomain->ActiveBase()) : -1;
    for (size_t i = 0; i < mLayers.size(); ++i)
    {
        const char* reason = "";
        const bool ready = LayerReady(static_cast<int>(i), &reason);
        const HexWorldViewLayer& l = mLayers[i];
        fn(LayerInfo{ l.id.c_str(), l.label.c_str(), l.group.c_str(), l.ownerName.c_str(), l.hotkey.c_str(), ready, reason,
                      static_cast<int>(i) == active });
    }
}

void HexWorldView::Update(const Dia::SimTime::SimTimeContext& ctx)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (!mDomain) { return; }
    OnSizeChanged();
    CheckAvailability();

    if (mDeps.windowSize)
    {
        const Vector2D win = mDeps.windowSize();
        if (win.x != mFitW || win.y != mFitH) { mNeedFit = true; } // window resized: refit
    }
    if (mNeedFit) { FitCamera(); }

    InputSnapshot snap;
    const bool haveInput = mDeps.readInput && mDeps.readInput(snap) && snap.pointer.valid;
    if (haveInput)
    {
        CameraInput in = snap.camera;
        in.dtSeconds = (ctx.timeScale > 0.0f) ? ctx.gameDt.AsFloatInSeconds() / ctx.timeScale : kFrameDt; // unscaled: pan works while paused or slowed
        if (in.dtSeconds <= 0.0f || in.dtSeconds > 0.25f) { in.dtSeconds = kFrameDt; }
        in.mouseX = snap.pointer.x;
        in.mouseY = snap.pointer.y;
        in.dragActive = snap.pointer.middle || snap.pointer.right;
        if (in.dragActive && mHavePrevMouse)
        {
            in.dragDeltaX = snap.pointer.x - mPrevMouseX;
            in.dragDeltaY = snap.pointer.y - mPrevMouseY;
        }
        mPrevMouseX = snap.pointer.x;
        mPrevMouseY = snap.pointer.y;
        mHavePrevMouse = true;
        mCamera.Update(in);
    }

    if (mDeps.setCamera)
    {
        if (!mCameraSaved && mDeps.getCamera)
        {
            mDeps.getCamera(mSavedX, mSavedY, mSavedZoom);
            mCameraSaved = true;
        }
        mDeps.setCamera(mCamera.State().centreX, mCamera.State().centreY, mCamera.State().zoom);
    }

    if (haveInput)
    {
        mDomain->SubmitPointerFrame(snap.pointer, PickerView());
        if (!mFirstPointerLogged)
        {
            mFirstPointerLogged = true;
            DIA_LOG_DEBUG("HWV", "HexWorldView: first pointer frame submitted to the viewer");
        }
    }
}

void HexWorldView::Draw(Dia::Core::IDebugDraw& draw)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (!mDomain) { return; }
    OnSizeChanged(); // a sim tick may have changed the size since the last Update
    CheckAvailability();
    mDomain->Update(draw);
    const uint32_t dropped = draw.DroppedCount();
    if (dropped > mMaxDropped) { mMaxDropped = dropped; }
    const uint64_t uploads = mUploader->Uploads();
    if (uploads != mSeenUploads)
    {
        mSeenUploads = uploads;
        ++mUploadFrames;
    }
}

} // namespace HexWorld
} // namespace Draoi
