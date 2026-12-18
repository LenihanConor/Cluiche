#ifdef DIA_DEBUG

#include <DraoiHexWorldView/HexWorldView.h>

#include <DiaCore/Core/Assert.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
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
        if (view->mGuardedReads++ == 0)
        {
            DIA_LOG_WARNING("HWV", "HexWorldView: offer %dx%d disagrees with the grid (%u cells), showing zeros for the frame",
                d.width, d.height, count);
        }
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

void HexWorldView::DetailBinding::Build(uint32_t cellIndex, Dia::CellLayers::CellDetailBuilder& out)
{
    const uint32_t cells = static_cast<uint32_t>(view->mGrid->Dimensions().width) * static_cast<uint32_t>(view->mGrid->Dimensions().height);
    if (cellIndex >= cells) { return; }
    for (size_t i = 0; i < view->mLayers.size(); ++i)
    {
        const HexWorldViewLayer& l = view->mLayers[i];
        if (l.sourceIndex != sourceIndex) { continue; }
        const IHexWorldFieldOffer* offer = view->mBindings[i].offer;
        const GridDimensions d = offer->Dimensions();
        if (static_cast<uint32_t>(d.width) * static_cast<uint32_t>(d.height) != cells) { continue; } // grid and offer disagree for a frame
        view->mDetailScratch.assign(cells, 0.0f);
        const FieldOffer f = offer->OfferAt(l.offerIndex);
        f.read(f.ctx, view->mDetailScratch.data(), cells);
        char text[32];
        snprintf(text, sizeof(text), "%g", static_cast<double>(view->mDetailScratch[cellIndex]));
        out.Row(l.label.c_str(), text);
    }
}

void HexWorldView::OverlayBinding::Draw(Dia::Core::IDebugDraw& draw, const void* selection)
{
    if (!overlay->Available()) { return; }
    OverlaySelection sel{ false, 0 };
    const Dia::CellLayers::ICellSelectionView* view = static_cast<const Dia::CellLayers::ICellSelectionView*>(selection);
    if (view != nullptr && view->Count() > 0)
    {
        int64_t first = -1;
        view->ForEach([](uint32_t idx, void* user)
        {
            int64_t& f = *static_cast<int64_t*>(user);
            if (f < 0) { f = idx; }
        }, &first);
        if (first >= 0) { sel = OverlaySelection{ true, static_cast<uint32_t>(first) }; }
    }
    if (this->view != nullptr) { this->view->ScaleOverlayAlpha(true); }
    overlay->Draw(draw, sel);
    if (this->view != nullptr) { this->view->ScaleOverlayAlpha(false); }
}

// Forwards every draw call to the real sink; the viewer's CellField request is routed through the view, which re-issues it with
// the week crossfade and terrain shade layers around it (the viewer itself only knows one layer).
class HexWorldView::DrawTap : public Dia::Core::IDebugDraw
{
public:
    DrawTap(HexWorldView& view, Dia::Core::IDebugDraw& out) : mView(view), mOut(out) {}
    bool sawRequest = false;
    // Overlay alpha: <= 1 scales the alpha channel of every colour forwarded (set only around an overlay draw).
    void SetScale(float scale) { mScale = scale; }
    void RequestDraw(const Vector2D& a, float b, Dia::Core::RGBA c, Dia::Core::RGBA d) override { mOut.RequestDraw(a, b, Scale(c), Scale(d)); }
    void RequestDraw(const Vector2D& a, const Vector2D& b, Dia::Core::RGBA c) override { mOut.RequestDraw(a, b, Scale(c)); }
    void RequestDrawPoint(const Vector2D& a, Dia::Core::RGBA c) override { mOut.RequestDrawPoint(a, Scale(c)); }
    void RequestDrawRect(const Vector2D& a, const Vector2D& b, Dia::Core::RGBA c, Dia::Core::RGBA d) override { mOut.RequestDrawRect(a, b, Scale(c), Scale(d)); }
    void RequestDrawArc(const Vector2D& a, float b, float c, float d, Dia::Core::RGBA e) override { mOut.RequestDrawArc(a, b, c, d, Scale(e)); }
    void RequestDrawRay(const Vector2D& a, const Vector2D& b, float c, Dia::Core::RGBA d) override { mOut.RequestDrawRay(a, b, c, Scale(d)); }
    void RequestDraw(const Vector2D& a, const Vector2D& b, const Vector2D& c, Dia::Core::RGBA d, Dia::Core::RGBA e) override { mOut.RequestDraw(a, b, c, Scale(d), Scale(e)); }
    void RequestDrawText(const Vector2D& a, const char* b, float c, Dia::Core::RGBA d) override { mOut.RequestDrawText(a, b, c, Scale(d)); }
    void RequestDrawLine3D(const Dia::Maths::Vector3D& a, const Dia::Maths::Vector3D& b, Dia::Core::RGBA c) override { mOut.RequestDrawLine3D(a, b, Scale(c)); }
    void RequestDrawRay3D(const Dia::Maths::Vector3D& a, const Dia::Maths::Vector3D& b, float c, Dia::Core::RGBA d) override { mOut.RequestDrawRay3D(a, b, c, Scale(d)); }
    void RequestDrawBox3D(const Dia::Maths::Vector3D& a, const Dia::Maths::Vector3D& b, Dia::Core::RGBA c) override { mOut.RequestDrawBox3D(a, b, Scale(c)); }
    void RequestDrawSphere3D(const Dia::Maths::Vector3D& a, float b, Dia::Core::RGBA c) override { mOut.RequestDrawSphere3D(a, b, Scale(c)); }
    void RequestDrawArrow3D(const Dia::Maths::Vector3D& a, const Dia::Maths::Vector3D& b, float c, float d, Dia::Core::RGBA e) override { mOut.RequestDrawArrow3D(a, b, c, d, Scale(e)); }
    void RequestDrawCellField(const Dia::Core::CellFieldDrawRequest& r) override { sawRequest = true; mView.OnCellFieldRequest(mOut, r); }
    uint32_t DroppedCount() const override { return mOut.DroppedCount(); }
    const Vector2D& GetMousePixel() const override { return mOut.GetMousePixel(); }
private:
    Dia::Core::RGBA Scale(Dia::Core::RGBA c) const
    {
        if (mScale >= 1.0f) { return c; }
        return Dia::Core::RGBA(c.R(), c.G(), c.B(), static_cast<unsigned char>(static_cast<float>(c.A()) * mScale + 0.5f));
    }
    HexWorldView&         mView;
    Dia::Core::IDebugDraw& mOut;
    float                 mScale = 1.0f;
};

void HexWorldView::ScaleOverlayAlpha(bool on)
{
    if (mActiveTap != nullptr) { mActiveTap->SetScale(on ? mOverlayAlpha : 1.0f); }
}

double HexWorldView::NowMs() const
{
    if (mDeps.wallClockMs) { return mDeps.wallClockMs(); }
    using Clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count();
}

void HexWorldView::SetTransitionMs(float ms)
{
    const HexWorldViewTweakable& t = mDeps.config.tweakables.transitionMs;
    float v = (ms == ms) ? ms : 0.0f;
    if (t.hasRange) { v = std::min(std::max(v, t.min), t.max); }
    if (v < 0.0f) { v = 0.0f; }
    mTransitionMs = v;
    if (v <= 0.0f) { ResetTransitionState(); }
}

void HexWorldView::SetShadeStrength(float strength)
{
    const HexWorldViewTweakable& t = mDeps.config.tweakables.shadeStrength;
    float v = (strength == strength) ? strength : 0.0f;
    const float lo = t.hasRange ? t.min : 0.0f;
    const float hi = t.hasRange ? t.max : 1.0f;
    mShadeStrength = std::min(std::max(v, lo), hi);
}

void HexWorldView::SetOverlayAlpha(float alpha)
{
    const HexWorldViewTweakable& t = mDeps.config.tweakables.overlayAlpha;
    float v = (alpha == alpha) ? alpha : 1.0f;
    const float lo = t.hasRange ? t.min : 0.0f;
    const float hi = t.hasRange ? t.max : 1.0f;
    mOverlayAlpha = std::min(std::max(v, lo), hi);
}

void HexWorldView::ListLooks(const std::function<void(const LookInfo&)>& fn) const
{
    const HexWorldViewTweakables& t = mDeps.config.tweakables;
    const bool onShadeable = mTerrainShade;
    const char* shadeNote = "";
    if (mTerrainShade && mDomain && !mLayers.empty() && mDefaultLayer >= 0 && ActiveLayer()[0] != '\0' &&
        mLayers[static_cast<size_t>(mDefaultLayer)].id == ActiveLayer())
    {
        shadeNote = "n/a: the active layer is the terrain";
    }
    fn(LookInfo{ "transition_ms",  "Week blend",          false, mTransitionMs,  t.transitionMs.hasRange,  t.transitionMs.min,  t.transitionMs.max,  true, "" });
    fn(LookInfo{ "terrain_shade",  "Terrain under layer", true,  mTerrainShade ? 1.0f : 0.0f, false, 0.0f, 1.0f, true, shadeNote });
    fn(LookInfo{ "shade_strength", "Terrain mix",         false, mShadeStrength, true, t.shadeStrength.hasRange ? t.shadeStrength.min : 0.0f,
                 t.shadeStrength.hasRange ? t.shadeStrength.max : 1.0f, onShadeable, "" });
    fn(LookInfo{ "overlay_alpha",  "Overlay alpha",       false, mOverlayAlpha,  t.overlayAlpha.hasRange,  t.overlayAlpha.min,  t.overlayAlpha.max,  true, "" });
}

bool HexWorldView::SetLook(const char* id, float value)
{
    if (id == nullptr) { return false; }
    const std::string key(id);
    if (key == "transition_ms")  { SetTransitionMs(value); return true; }
    if (key == "terrain_shade")  { mTerrainShade = (value == value) && value >= 0.5f; return true; }
    if (key == "shade_strength") { SetShadeStrength(value); return true; }
    if (key == "overlay_alpha")  { SetOverlayAlpha(value); return true; }
    return false;
}

void HexWorldView::CompleteTransition()
{
    HEXWORLDVIEW_ASSERT_OWNER();
    ReleaseFade();
}

void HexWorldView::SetClockPaused(bool paused)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    mClockPaused = paused;
    if (paused) { ReleaseFade(); }
}

void HexWorldView::ReleaseFade()
{
    mFading = false;
    if (mPrevHandle.IsValid() && mDeps.cellField != nullptr) { mDeps.cellField->Destroy(mPrevHandle); }
    mPrevHandle = Dia::Core::CellFieldLayerHandle();
}

void HexWorldView::ReleaseShade()
{
    if (mShadeHeld && mShadeUploader && mDeps.registry != nullptr) { mShadeUploader->Update(nullptr, *mDeps.registry); }
    mShadeHeld = false;
}

void HexWorldView::ResetTransitionState()
{
    ReleaseFade();
    mLastValues.clear();
    mLastRequest = Dia::Core::CellFieldDrawRequest();
    mFadeBase = StringCRC::kZero;
    mFadeUploads = mUploader ? mUploader->Uploads() : 0;
}

void HexWorldView::OnCellFieldRequest(Dia::Core::IDebugDraw& draw, const Dia::Core::CellFieldDrawRequest& request)
{
    const StringCRC active = mDomain->ActiveBase();
    const int activeIndex = FindLayerByCrc(active);
    const uint64_t uploads = mUploader->Uploads();
    const bool bumped = uploads != mFadeUploads;
    mFadeUploads = uploads;

    uint32_t count = 0;
    const float* values = mUploader->BaseValues(active, count);
    const double now = NowMs();

    if (mTransitionMs <= 0.0f)
    {
        ResetTransitionState();
    }
    else if (active != mFadeBase || (!mLastValues.empty() && mLastValues.size() != count))
    {
        // Layer switch or size change: snap, no fade across different data.
        ReleaseFade();
        mLastValues.clear();
        mFadeBase = active;
    }
    else if (bumped && !mClockPaused && values != nullptr && count > 0 && mLastValues.size() == count)
    {
        // A new committed version of the same layer: park the previous values in a view-owned layer and fade to the new upload.
        if (!mPrevHandle.IsValid())
        {
            const Dia::Graphics::CellFieldValueKind kind = activeIndex >= 0 && mLayers[activeIndex].kind == FieldKind::Categorical
                ? Dia::Graphics::CellFieldValueKind::Category : Dia::Graphics::CellFieldValueKind::Float;
            const Dia::Graphics::CellFieldResult r = mDeps.cellField->CreateLayer(mGrid->Desc(), kind, mPrevHandle);
            if (!r.ok)
            {
                mPrevHandle = Dia::Core::CellFieldLayerHandle();
                DIA_LOG_WARNING("HWV", "HexWorldView: previous-upload layer could not be created (%s), snapping", r.error ? r.error : "unknown");
            }
        }
        if (mPrevHandle.IsValid())
        {
            const Dia::Graphics::CellFieldResult u = mDeps.cellField->Update(mPrevHandle, mLastValues.data(), count);
            if (u.ok)
            {
                mPrevRequest = mLastRequest;
                mPrevRequest.layer = mPrevHandle;
                mFadeStartMs = now;
                mFading = true;
            }
            else { ReleaseFade(); }
        }
    }

    if (mTransitionMs > 0.0f)
    {
        mFadeBase = active;
        if (values != nullptr && count > 0 && (bumped || mLastValues.empty())) { mLastValues.assign(values, values + count); }
        mLastRequest = request;
    }

    float t = 1.0f;
    if (mFading)
    {
        const double elapsed = now - mFadeStartMs;
        t = mTransitionMs > 0.0f ? static_cast<float>(elapsed / static_cast<double>(mTransitionMs)) : 1.0f;
        if (!(t < 1.0f)) { ReleaseFade(); t = 1.0f; }
        else if (t < 0.0f) { t = 0.0f; }
    }

    if (mFading)
    {
        Dia::Core::CellFieldDrawRequest prev = mPrevRequest;
        prev.elevationLayer = request.elevationLayer;
        prev.hillshadeStrength = request.hillshadeStrength;
        prev.opacity = 1.0f;
        draw.RequestDrawCellField(prev);
        mDrawn.push_back({ DrawnLayer::Role::Previous, 1.0f });
    }
    Dia::Core::CellFieldDrawRequest out = request;
    out.opacity = t;
    draw.RequestDrawCellField(out);
    mDrawn.push_back({ DrawnLayer::Role::Active, t });

    // Terrain shade: the default (Relief) look over the data layer at shade_strength; never over the default layer itself.
    const bool wantShade = mTerrainShade && mShadeStrength > 0.0f && activeIndex >= 0 && activeIndex != mDefaultLayer &&
                           LayerReady(mDefaultLayer, nullptr) && mShadeUploader != nullptr;
    if (wantShade)
    {
        const Dia::CellLayers::CellLayerDesc* base = mDeps.registry->Find(mBindings[mDefaultLayer].crc);
        if (base != nullptr)
        {
            mShadeUploader->Update(base, *mDeps.registry);
            Dia::Core::CellFieldDrawRequest shade = mShadeUploader->DrawRequest();
            mShadeHeld = true;
            if (shade.layer.IsValid())
            {
                shade.opacity = mShadeStrength;
                draw.RequestDrawCellField(shade);
                mDrawn.push_back({ DrawnLayer::Role::Shade, mShadeStrength });
            }
        }
    }
    else
    {
        ReleaseShade();
    }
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
    mNoLayers.store(mLayers.empty(), std::memory_order_relaxed);

    mTerrainShade = mDeps.config.terrainShade;
    if (mDeps.config.tweakables.transitionMs.present) { SetTransitionMs(mDeps.config.tweakables.transitionMs.value); }
    if (mDeps.config.tweakables.shadeStrength.present) { SetShadeStrength(mDeps.config.tweakables.shadeStrength.value); }
    if (mDeps.config.tweakables.overlayAlpha.present) { SetOverlayAlpha(mDeps.config.tweakables.overlayAlpha.value); }

    // One detail provider per offering system that has at least one config layer; addresses stay stable (sized once).
    std::vector<uint32_t> seen;
    for (const HexWorldViewLayer& l : mLayers)
    {
        if (std::find(seen.begin(), seen.end(), l.sourceIndex) == seen.end()) { seen.push_back(l.sourceIndex); }
    }
    mDetailBindings.resize(seen.size());
    for (size_t i = 0; i < seen.size(); ++i)
    {
        mDetailBindings[i].view = this;
        mDetailBindings[i].sourceIndex = seen[i];
    }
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
        if (s.offer != nullptr)
        {
            // A sim with no world yet reports 0 x 0; HexTopology needs >= 1 x 1, so the view holds a 1 x 1 placeholder until it grows.
            GridDimensions d = s.offer->Dimensions();
            d.width  = (std::max)(d.width, 1);
            d.height = (std::max)(d.height, 1);
            return d;
        }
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
        d.schemaKey = l.schemaKey.empty() ? mBindings[i].crc : StringCRC(l.schemaKey.c_str()); // "<sidecar for>/<key>" when the config names a sidecar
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
    if (!RegisterDetails())
    {
        UnregisterLayers();
        return false;
    }
    return true;
}

bool HexWorldView::RegisterDetails()
{
    using Dia::CellLayers::CellDetailRegisterResult;
    UnregisterDetails();
    mDetailSources.clear();
    mDetailActive = mDomain ? mDomain->ActiveBase() : mBindings[mDefaultLayer].crc;
    const int active = FindLayerByCrc(mDetailActive);
    if (active >= 0) { mDetailSources.push_back(mLayers[active].sourceIndex); } // the active layer's system is listed first
    for (const DetailBinding& b : mDetailBindings)
    {
        if (std::find(mDetailSources.begin(), mDetailSources.end(), b.sourceIndex) == mDetailSources.end()) { mDetailSources.push_back(b.sourceIndex); }
    }
    for (uint32_t src : mDetailSources)
    {
        for (DetailBinding& b : mDetailBindings)
        {
            if (b.sourceIndex != src) { continue; }
            const char* name = mDeps.sources[src].ownerName;
            if (mDeps.registry->Details().Register(&mGrid->Desc(), name, fastdelegate::MakeDelegate(&b, &DetailBinding::Build)) != CellDetailRegisterResult::Ok)
            {
                DIA_LOG_ERROR("HWV", "HexWorldView: registering the cell detail provider '%s' failed", name);
            }
        }
    }
    for (const ExtraDetail& e : mExtraDetails)
    {
        if (mDeps.registry->Details().Register(&mGrid->Desc(), e.name.c_str(), e.fn) != CellDetailRegisterResult::Ok)
        {
            DIA_LOG_ERROR("HWV", "HexWorldView: registering the cell detail provider '%s' failed", e.name.c_str());
        }
    }
    mDetailsRegistered = true;
    return true;
}

void HexWorldView::UnregisterDetails()
{
    if (!mDetailsRegistered || mDeps.registry == nullptr || !mGrid) { return; }
    for (const DetailBinding& b : mDetailBindings) { mDeps.registry->Details().Unregister(&mGrid->Desc(), mDeps.sources[b.sourceIndex].ownerName); }
    for (const ExtraDetail& e : mExtraDetails) { mDeps.registry->Details().Unregister(&mGrid->Desc(), e.name.c_str()); }
    mDetailsRegistered = false;
}

void HexWorldView::RefreshDetailsIfActiveChanged()
{
    if (mDomain && mDetailsRegistered && mDomain->ActiveBase() != mDetailActive) { RegisterDetails(); }
}

bool HexWorldView::RegisterOverlay(OverlayBinding& b)
{
    Dia::CellLayers::CellOverlayDesc d;
    d.id = b.crc;
    d.group.Append("Overlays");
    d.label.Append(b.overlay->Label());
    d.draw = fastdelegate::MakeDelegate(&b, &OverlayBinding::Draw);
    if (mDeps.registry->RegisterOverlay(d) != CellRegisterResult::Ok)
    {
        DIA_LOG_ERROR("HWV", "HexWorldView: registering overlay '%s' failed", b.overlay->Id());
        return false;
    }
    b.registered = true;
    if (mDomain && b.overlay->DefaultEnabled()) { mDomain->ToggleOverlay(b.crc); } // viewer state starts off
    return true;
}

void HexWorldView::RegisterOverlays()
{
    for (const std::unique_ptr<OverlayBinding>& b : mOverlays) { RegisterOverlay(*b); }
}

void HexWorldView::UnregisterOverlays()
{
    if (mDeps.registry == nullptr) { return; }
    for (const std::unique_ptr<OverlayBinding>& b : mOverlays)
    {
        if (b->registered) { mDeps.registry->UnregisterOverlay(b->crc); }
        b->registered = false;
    }
}

const HexWorldView::OverlayBinding* HexWorldView::FindOverlay(const char* id) const
{
    if (id == nullptr) { return nullptr; }
    for (const std::unique_ptr<OverlayBinding>& b : mOverlays)
    {
        if (std::strcmp(b->overlay->Id(), id) == 0) { return b.get(); }
    }
    return nullptr;
}

void HexWorldView::UnregisterLayers()
{
    if (mDeps.registry == nullptr) { return; }
    UnregisterDetails();
    // Unregister is a no-op for ids that were never registered (partial failure path).
    for (const LayerBinding& b : mBindings) { mDeps.registry->Unregister(b.crc); }
    mLayersRegistered = false;
}

bool HexWorldView::Build()
{
    HEXWORLDVIEW_ASSERT_OWNER();
    DIA_TRACE_ZONE("HexWorldView::Build", Dia::Observation::Trace::Category::kNone);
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
    mShadeUploader = Dia::Core::MakeUnique<Dia::CellLayers::LayerUploader>(*mDeps.cellField, mDeps.schema);
    mFadeBase = StringCRC::kZero;
    mFadeUploads = 0;
    mDomain = Dia::Core::MakeUnique<Dia::CellLayers::CellLayerViewerDomain>(*mDeps.registry, *mUploader, mDeps.schema,
        Dia::CellLayers::CellLayerViewerDomain::ViewFn(fastdelegate::MakeDelegate(this, &HexWorldView::PickerView)));
    mDomain->SetBase(mBindings[mDefaultLayer].crc);
    RegisterOverlays();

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
    mActiveUnavailable.store(false, std::memory_order_relaxed);
    DIA_LOG_INFO("HWV", "HexWorldView: built (%u layers, %u grids)", mDeps.registry->LayerCount(), mDeps.registry->GridCount());
    return true;
}

void HexWorldView::Teardown()
{
    HEXWORLDVIEW_ASSERT_OWNER();
    const bool wasBuilt = mDomain.Get() != nullptr;
    if (mDomain && mCommandsRegistered && mDeps.registrar != nullptr)
    {
        mDomain->UnregisterCommands(*mDeps.registrar); // handlers capture the domain
    }
    mCommandsRegistered = false;

    UnregisterOverlays();
    if (mDeps.registry != nullptr && mLayersRegistered)
    {
        UnregisterLayers();
    }

    ReleaseFade();
    mLastValues.clear();
    mShadeHeld = false;
    mDrawn.clear();
    mDomain.Reset();
    mShadeUploader.Reset(); // releases the shade layer
    mUploader.Reset(); // releases the CellField layers it holds

    if (mCameraSaved && mDeps.setCamera) { mDeps.setCamera(mSavedX, mSavedY, mSavedZoom); }
    mCameraSaved = false;
    mActiveUnavailable.store(false, std::memory_order_relaxed);
    if (wasBuilt) { DIA_LOG_INFO("HWV", "HexWorldView: torn down"); }
}

void HexWorldView::OnSizeChanged()
{
    HEXWORLDVIEW_ASSERT_OWNER();
    const GridDimensions target = TargetDims();
    if (SameDims(target, mGrid->Dimensions())) { return; }

    const StringCRC base = mDomain ? mDomain->ActiveBase() : StringCRC::kZero;
    ResetTransitionState();
    ReleaseShade();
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
    mActiveUnavailable.store(true, std::memory_order_relaxed); // sticky until SetLayer / Build / Teardown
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
    const bool ok = mDomain->SetBase(mBindings[i].crc);
    if (ok) { mActiveUnavailable.store(false, std::memory_order_relaxed); }
    RefreshDetailsIfActiveChanged();
    return ok;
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

bool HexWorldView::SelectCell(int x, int y)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (!mDomain || !mGrid) { return false; }
    const GridDimensions d = mGrid->Dimensions();
    if (x < 0 || y < 0 || x >= d.width || y >= d.height) { return false; }
    Dia::CellLayers::CellSelection* sel = mDeps.registry->SelectionFor(&mGrid->Desc());
    if (sel == nullptr) { return false; }
    return Dia::CellLayers::SelectionTools::SelectCell(*sel, x, y).ok;
}

void HexWorldView::ClearSelection()
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (!mDomain || !mGrid) { return; }
    if (Dia::CellLayers::CellSelection* sel = mDeps.registry->SelectionFor(&mGrid->Desc()))
    {
        Dia::CellLayers::SelectionTools::ClearSelection(*sel);
    }
}

bool HexWorldView::HasSelection() const
{
    int x, y;
    return GetSelection(x, y);
}

bool HexWorldView::GetSelection(int& x, int& y) const
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (!mDomain || !mGrid) { return false; }
    const Dia::CellLayers::ICellSelectionView* view = mDeps.registry->SelectionView(&mGrid->Desc());
    if (view == nullptr || view->Count() == 0) { return false; }
    int first = -1;
    view->ForEach([](uint32_t idx, void* user)
    {
        int& f = *static_cast<int*>(user);
        if (f < 0) { f = static_cast<int>(idx); }
    }, &first);
    if (first < 0) { return false; }
    const int w = mGrid->Dimensions().width;
    x = first % w;
    y = first / w;
    return true;
}

bool HexWorldView::AddDetailProvider(const char* name, Dia::CellLayers::CellDetailProviderFn fn)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (!mDomain || name == nullptr || name[0] == '\0' || !fn) { return false; }
    const auto result = mDeps.registry->Details().Register(&mGrid->Desc(), name, fn);
    if (result != Dia::CellLayers::CellDetailRegisterResult::Ok)
    {
        DIA_LOG_ERROR("HWV", "HexWorldView: extra cell detail provider '%s' rejected (%d)", name, static_cast<int>(result));
        return false;
    }
    mExtraDetails.push_back(ExtraDetail{ name, fn });
    return true;
}

bool HexWorldView::AddOverlay(IHexWorldOverlay* overlay)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    if (overlay == nullptr || overlay->Id() == nullptr || overlay->Id()[0] == '\0' || FindOverlay(overlay->Id()) != nullptr) { return false; }
    std::unique_ptr<OverlayBinding> b(new OverlayBinding());
    b->view = this;
    b->overlay = overlay;
    b->crc = StringCRC(overlay->Id());
    if (mDomain && !RegisterOverlay(*b)) { return false; }
    mOverlays.push_back(std::move(b));
    return true;
}

bool HexWorldView::SetOverlayEnabled(const char* id, bool enabled)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    const OverlayBinding* b = FindOverlay(id);
    if (b == nullptr || !mDomain || !b->registered) { return false; }
    if (mDomain->IsOverlayEnabled(b->crc) != enabled) { return mDomain->ToggleOverlay(b->crc); }
    return true;
}

void HexWorldView::ListOverlays(const std::function<void(const OverlayInfo&)>& fn) const
{
    HEXWORLDVIEW_ASSERT_OWNER();
    for (const std::unique_ptr<OverlayBinding>& b : mOverlays)
    {
        const bool enabled = mDomain ? mDomain->IsOverlayEnabled(b->crc) : false;
        fn(OverlayInfo{ b->overlay->Id(), b->overlay->Label(), enabled, b->overlay->Available() });
    }
}

void HexWorldView::Update(const Dia::SimTime::SimTimeContext& ctx)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    DIA_PROFILE_SCOPE("HexWorldView::Update", Dia::Observation::Profile::Category::kNone);
    if (!mDomain) { return; }
    OnSizeChanged();
    CheckAvailability();
    RefreshDetailsIfActiveChanged(); // a cells.layer.* command or a fallback may have changed the active layer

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
        // The viewer ignores a press that starts off the map; a plain click that starts and ends off the map clears the selection.
        const bool pressed  = snap.pointer.left && !mPrevLeft;
        const bool released = !snap.pointer.left && mPrevLeft;
        const bool onMap = Dia::CellLayers::CellPicker::Pick(PickerView(), snap.pointer.x, snap.pointer.y, mGrid->Desc()).valid;
        if (pressed) { mPressedOffMap = !onMap; }
        if (released && mPressedOffMap && !onMap && !snap.pointer.shift && !snap.pointer.ctrl && !snap.pointer.alt) { ClearSelection(); }
        if (released) { mPressedOffMap = false; }
        mPrevLeft = snap.pointer.left;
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
    DIA_PROFILE_SCOPE("HexWorldView::Draw", Dia::Observation::Profile::Category::kNone);
    if (!mDomain) { return; }
    OnSizeChanged(); // a sim tick may have changed the size since the last Update
    CheckAvailability();
    mDrawn.clear();
    DrawTap tap(*this, draw);
    mActiveTap = &tap;
    mDomain->Update(tap);
    mActiveTap = nullptr;
    if (!tap.sawRequest) { ReleaseFade(); ReleaseShade(); } // nothing drawn this frame: hold no extra layers
    const uint32_t dropped = draw.DroppedCount();
    if (dropped > mMaxDropped) { mMaxDropped = dropped; }
    const uint64_t uploads = mUploader->Uploads();
    if (uploads != mSeenUploads)
    {
        mSeenUploads = uploads;
        ++mUploadFrames;
    }
    PublishMetrics();
}

Dia::Observation::Health::Health HexWorldView::Report() const
{
    using Dia::Observation::Health::HealthStatus;
    Dia::Observation::Health::Health h{ HealthStatus::kOK, 0u, mFallbacks.load(std::memory_order_relaxed), StringCRC() };
    if (mNoLayers.load(std::memory_order_relaxed))
    {
        h.status = HealthStatus::kFailing;
        h.errors = 1u;
        h.reason = StringCRC("no_layers");
    }
    else if (mActiveUnavailable.load(std::memory_order_relaxed))
    {
        h.status = HealthStatus::kDegraded;
        h.reason = StringCRC("layer_unavailable");
    }
    return h;
}

namespace
{
const Dia::Observation::Metric::MetricInfo kUploadInfo     { "HexWorldView uploads",       "Frames in which the view uploaded layer data", "count" };
const Dia::Observation::Metric::MetricInfo kReadFailInfo   { "HexWorldView read failures", "Layer reads that failed or were refused by the size guard", "count" };
const Dia::Observation::Metric::MetricInfo kDroppedInfo    { "HexWorldView dropped lines", "Largest debug-draw dropped count seen at the end of a view draw", "lines" };
}

void HexWorldView::RegisterMetrics(Dia::Observation::Metric::MetricRegistry& registry)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    mUploadMetric   = registry.RegisterCounter(StringCRC("hexworld_view.upload_count"), kUploadInfo);
    mReadFailMetric = registry.RegisterCounter(StringCRC("hexworld_view.read_failures"), kReadFailInfo);
    mDroppedMetric  = registry.RegisterGauge(StringCRC("hexworld_view.dropped_lines"), kDroppedInfo);
    mPubUploads = mUploadFrames;          // count from registration
    mPubReadFailures = ReadFailures();
    mDroppedMetric->Set(static_cast<double>(mMaxDropped));
}

void HexWorldView::UnregisterMetrics(Dia::Observation::Metric::MetricRegistry& registry)
{
    HEXWORLDVIEW_ASSERT_OWNER();
    mUploadMetric = nullptr;
    mReadFailMetric = nullptr;
    mDroppedMetric = nullptr;
    registry.Unregister(StringCRC("hexworld_view.upload_count"));
    registry.Unregister(StringCRC("hexworld_view.read_failures"));
    registry.Unregister(StringCRC("hexworld_view.dropped_lines"));
}

void HexWorldView::PublishMetrics()
{
    if (mUploadMetric == nullptr) { return; }
    if (mUploadFrames < mPubUploads) { mPubUploads = mUploadFrames; } // Build reset the counter
    mUploadMetric->Inc(mUploadFrames - mPubUploads);
    mPubUploads = mUploadFrames;
    const uint64_t failures = ReadFailures();
    if (failures < mPubReadFailures) { mPubReadFailures = failures; } // the uploader was recreated
    mReadFailMetric->Inc(failures - mPubReadFailures);
    mPubReadFailures = failures;
    mDroppedMetric->Set(static_cast<double>(mMaxDropped));
}

} // namespace HexWorld
} // namespace Draoi

#endif // DIA_DEBUG
