// Shared in-game hex world data view: hosts the DiaCellLayers viewer over whatever IHexWorldFieldOffer sims offer.
// Extracted from CoW's WorldGenViewHost (generic half): grid and registry registration, in-place grid rebuild on a
// dimension change, layer binding, uploader and viewer construction, Update (input -> camera -> pointer frame) and Draw
// (version-gated upload). Plain class, no modules (PD-012): the application owns an instance, binds the camera and input
// modules into the function ports, registers Viewer() with its debug-domain registry and DebugLayer() with its debug
// layer manager. The view registers none of those itself.
//
// Config picks, sims offer: only the layers the resolved HexWorldViewConfigResult lists are registered; a field an
// offer provides but the config omits is never registered. Not-ready sims keep their layers listed but disabled.
//
// Threading: every public entry point runs on the thread that constructed the view (asserted in Debug; IsOwnerThread()
// is the testable query). No mutex-guarded cross-PU reads.
//
// Selection / hover / detail: click selects one cell (the viewer's pointer frame), SelectCell/ClearSelection/GetSelection drive
// the same CellSelection. One cell-detail provider is registered per offering system (active layer's system first); callers
// add more with AddDetailProvider. Overlays: AddOverlay hosts a non-owning IHexWorldOverlay, drawn only when enabled and
// Available(). Registrations are removed by Teardown (the overlay list and extra providers are kept for a re-Build).
//
// Week transition: transition_ms (0 = snap) crossfades the previous upload into the new one over WALL time on a version bump of
// the active layer: the previous values are re-uploaded into a view-owned CellField layer drawn at opacity 1, the new upload is
// drawn over it at opacity 0 -> 1. Lands on the exact committed values; CompleteTransition() (or SetClockPaused(true)) finishes
// a fade at once, a bump while the clock is paused snaps. A layer switch or size change clears any fade. At most two CellField
// uploads are held for the active layer (the uploader's, plus the previous one during a fade).
// Terrain shade: terrain_shade draws the default (Relief) layer a second time, over the active data layer, at opacity
// shade_strength (0 = data only, 1 = terrain only). Never drawn when the active layer is the default layer. It never takes part
// in the week transition. Uses the per-layer opacity of CellFieldDrawRequest.
//
// Observation (AC 13): Build is traced, Update/Draw are profiled, Build/Teardown and fallbacks are logged. The view is its own
// IHealthReporter ("hexworld.view": Failing = the config left no layers, Degraded = the active layer fell back or is unavailable,
// cleared by a successful SetLayer/Build, OK otherwise) and publishes hexworld_view.upload_count / .read_failures / .dropped_lines
// through RegisterMetrics(registry) / UnregisterMetrics(registry). The view registers itself with neither: the application wires
// both (health registry, MetricRegistry::Instance()) and unregisters them before the view is destroyed.
// Spec: docs/specs/features/draoi/extract-hexworld-view.md
#pragma once

// The view hosts CellLayerViewerDomain, which is DIA_DEBUG only, so the whole view is a debug facility.
#ifdef DIA_DEBUG

#include <DraoiHexWorld/IHexWorldFieldOffer.h>
#include <DraoiHexWorld/IHexWorldOverlay.h>
#include <DraoiHexWorld/SharedWorldHexGrid.h>
#include <DraoiHexWorld/WorldHexGrid.h>
#include <DraoiHexWorldView/HexWorldViewConfig.h>
#include <DraoiHexWorldView/WorldCameraController.h>

#include <DiaCellLayers/CellDetailRegistry.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaCellLayers/SelectionTools.h>
#include <DiaCellLayers/CellPicker.h>
#include <DiaCellLayers/CellLayerViewerDomain.h>
#include <DiaCellLayers/LayerUploader.h>
#include <DiaCellLayers/MirrorQueries.h>
#include <DiaCellLayers/SelectionInput.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/DebugDraw/IDebugDraw.h>
#include <DiaCore/DebugDraw/IVisualDebugger.h>
#include <DiaCore/Memory/UniquePtr.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <DiaGraphics/CellField/CellFieldRegistry.h>
#include <DiaMaths/Vector/Vector2D.h>
#include <DiaObservation/Health/IHealthReporter.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/Gauge.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace Dia { namespace ValueSchema { class ValueSchemaService; } }
namespace Dia { namespace Observation { namespace Metric { class MetricRegistry; } } }

namespace Draoi
{
namespace HexWorld
{

class HexWorldView : public Dia::Observation::Health::IHealthReporter
{
public:
    // One frame of raw input, already mapped: the viewer's pointer frame plus the camera keys and wheel.
    struct InputSnapshot
    {
        Dia::CellLayers::SelectionInput::PointerFrame pointer;
        CameraInput                                   camera; // keys + wheel + mouse; drag and dt are filled by the view
    };

    struct Deps
    {
        // Required.
        Dia::CellLayers::CellLayerRegistry*         registry  = nullptr;
        Dia::Graphics::CellFieldRegistry*           cellField = nullptr;
        // Optional.
        const Dia::ValueSchema::ValueSchemaService* schema    = nullptr;
        Draoi::HexWorld::SharedWorldHexGrid*        sharedGrid = nullptr; // null = the view keeps a private grid
        Dia::CellLayers::IMirrorQueryRegistrar*     registrar = nullptr;  // sim-hosted cells.* commands; null = not registered

        // What the loaded sims offer, and the resolved config (HexWorldViewConfig::Load*) naming which offers to show.
        // config.layers[i].sourceIndex / offerIndex index into sources / that offer's OfferAt().
        std::vector<HexWorldOfferSource> sources;
        HexWorldViewConfigResult         config;
        // Layer shown first and the fallback when the active layer's sim is not ready. Empty or unknown = the first config layer.
        std::string                      defaultLayerId;

        // Ports (the application binds Camera2DModule / InputStreamModule to these).
        std::function<Dia::Maths::Vector2D()>        windowSize;  // viewport pixels
        std::function<void(float&, float&, float&)>  getCamera;   // centreX, centreY, zoom
        std::function<void(float, float, float)>     setCamera;   // centreX, centreY, zoom
        std::function<bool(InputSnapshot&)>          readInput;   // false = no input this frame
        // Wall-clock milliseconds (monotonic) for the week transition. Null = std::chrono::steady_clock.
        std::function<double()>                      wallClockMs;
    };

    // One row of the layer list: a layer is listed even when its sim is not ready (enabled false, reason set).
    struct LayerInfo
    {
        const char* id;
        const char* label;
        const char* group;
        const char* owner;
        const char* hotkey;
        bool        enabled;
        const char* reason; // empty when enabled
        bool        active;
    };

    explicit HexWorldView(const Deps& deps);
    ~HexWorldView() override;
    HexWorldView(const HexWorldView&)            = delete;
    HexWorldView& operator=(const HexWorldView&) = delete;

    // Registers the config's layers, builds uploader and viewer, registers the cells.* commands. False when nothing could be shown.
    bool Build();
    // Once per Sim frame: size check, availability fallback, input -> camera -> pointer frame.
    void Update(const Dia::SimTime::SimTimeContext& ctx);
    // Once per draw (from DebugLayer()): drives the viewer, which does the version-gated upload and the CellField draw request.
    void Draw(Dia::Core::IDebugDraw& draw);
    // Unregisters commands and layers, destroys viewer and uploader, restores the camera. Idempotent.
    void Teardown();
    bool IsBuilt() const { return mDomain.Get() != nullptr; }

    // Re-syncs the grid with the offer's Dimensions(); a no-op when they match. Update and Draw call this themselves.
    void OnSizeChanged();

    // Layer switching. False and unchanged when the id is unknown, the sim is not ready, or the view is not built.
    bool SetLayer(const char* id);
    // Switches to the layer whose config hotkey is `key` (case-insensitive). False when none, or its sim is not ready (inert).
    bool OnHotkey(const char* key);
    const char* ActiveLayer() const; // empty when not built
    void ListLayers(const std::function<void(const LayerInfo&)>& fn) const;
    uint32_t LayerCount() const { return static_cast<uint32_t>(mLayers.size()); }

    // ---- Selection (the active grid's DiaCellLayers selection) ----
    // Replaces the selection with one cell. False when (x, y) is outside the grid or the view is not built.
    bool SelectCell(int x, int y);
    void ClearSelection();
    bool HasSelection() const;
    // First selected cell (row-major); false when nothing is selected.
    bool GetSelection(int& x, int& y) const;

    // ---- Cell details (rows shown in the HexWorld Viewer) ----
    // Registers an extra provider (CoW content) against the view's grid. False when not built, the name is empty or taken, or the
    // registry is full. The delegate's target must outlive Teardown. Kept across a re-Build.
    bool AddDetailProvider(const char* name, Dia::CellLayers::CellDetailProviderFn fn);

    // ---- Overlays ----
    struct OverlayInfo
    {
        const char* id;
        const char* label;
        bool        enabled;
        bool        available;
    };
    // Hosts a game overlay (non-owning; the overlay must outlive Teardown). Enabled state starts at DefaultEnabled().
    // False when null, the id is empty or already hosted, or the registry is full.
    bool AddOverlay(IHexWorldOverlay* overlay);
    bool SetOverlayEnabled(const char* id, bool enabled);
    void ListOverlays(const std::function<void(const OverlayInfo&)>& fn) const;
    uint32_t OverlayCount() const { return static_cast<uint32_t>(mOverlays.size()); }
    // overlay_alpha look number from the view config (present == false when neither sidecar nor config supplied one).
    const HexWorldViewTweakable& OverlayAlpha() const { return mDeps.config.tweakables.overlayAlpha; }
    // Live overlay alpha (1 = overlays draw unchanged): the config value until SetOverlayAlpha, clamped to the sidecar range.
    // Scales the alpha channel of everything the hosted overlays draw.
    float OverlayAlphaValue() const { return mOverlayAlpha; }
    void  SetOverlayAlpha(float alpha);
    // Largest IDebugDraw::DroppedCount() seen at the end of a viewer draw (overlay lines included).
    uint32_t DroppedLineCount() const { return mMaxDropped; }

    // The application registers these (the view does not): the viewer's debug domain and the IVisualDebugger.
    Dia::CellLayers::CellLayerViewerDomain* Viewer() { return mDomain.Get(); }
    Dia::Debug::IVisualDebugger&            DebugLayer() { return mDebugLayer; }

    // Frames in which the viewer uploaded layer data (a layer switch counts once; an unchanged revision adds none).
    uint32_t UploadCount() const { return mUploadFrames; }
    // Uploader read/update failures plus offer reads refused by the size-mismatch guard (grid and offer disagreeing for a frame).
    uint64_t ReadFailures() const { return mGuardedReads + (mUploader ? mUploader->ReadFailures() : 0u); }
    // Largest IDebugDraw::DroppedCount() seen at the end of a viewer draw.
    uint32_t DroppedCount() const { return mMaxDropped; }
    // Times the active layer became unavailable and the view fell back to the default layer.
    uint32_t FallbackCount() const { return mFallbacks.load(std::memory_order_relaxed); }

    // ---- Observation ----
    // IHealthReporter. Lock-free (atomics only): safe to poll from another thread.
    Dia::Core::StringCRC GetReporterName() const override { return Dia::Core::StringCRC("hexworld.view"); }
    Dia::Observation::Health::Health Report() const override;
    Dia::Observation::Health::HealthStatus HealthState() const { return Report().status; }
    // Registers hexworld_view.upload_count / read_failures (counters) and dropped_lines (gauge) and publishes from Draw. Counts
    // from the moment of registration; idempotent. UnregisterMetrics retires them (idempotent, also safe after Teardown).
    void RegisterMetrics(Dia::Observation::Metric::MetricRegistry& registry);
    void UnregisterMetrics(Dia::Observation::Metric::MetricRegistry& registry);

    const WorldHexGrid&            Grid() const { return *mGrid; }
    const WorldCameraController&   Camera() const { return mCamera; }

    // ---- Week transition and terrain shade (tweakables: sidecar default and range, never literals) ----
    float TransitionMs() const { return mTransitionMs; }
    void  SetTransitionMs(float ms);              // clamped to the sidecar range (>= 0); 0 completes any fade and snaps from now on
    bool  TerrainShade() const { return mTerrainShade; }
    void  SetTerrainShade(bool on) { mTerrainShade = on; }
    float ShadeStrength() const { return mShadeStrength; }
    void  SetShadeStrength(float strength);       // clamped to the sidecar range (default [0, 1])
    bool  IsTransitioning() const { return mFading; }
    // Finishes a running fade at once (the next draw shows the exact committed values). Call it when the game clock pauses, or
    // call SetClockPaused(true), which does the same and makes bumps snap while it stays paused.
    void  CompleteTransition();
    void  SetClockPaused(bool paused);
    // ---- Look controls: one typed list over the four live look numbers (the panel's LOOK block) ----
    // id is the sidecar key (transition_ms, terrain_shade, shade_strength, overlay_alpha). Bool looks carry 0 / 1 and no range; a
    // float look has a range only when the sidecar (or config) supplied one. enabled is false for terrain_shade's dependants while
    // terrain_shade is off. note is empty or a short reason the look has no effect right now.
    struct LookInfo
    {
        const char* id;
        const char* label;
        bool        isBool;
        float       value;
        bool        hasRange;
        float       min;
        float       max;
        bool        enabled;
        const char* note;
    };
    void ListLooks(const std::function<void(const LookInfo&)>& fn) const;
    // Sets one look live (clamped to its range; a bool look takes value >= 0.5). False for an unknown id.
    bool SetLook(const char* id, float value);

    // CellField uploads held for the active layer: 1, or 2 during a fade.
    uint32_t HeldUploadCount() const { return mDomain ? (mFading ? 2u : 1u) : 0u; }

    // What the last Draw submitted, in draw order, with each layer's opacity (so the ramp can be asserted).
    struct DrawnLayer
    {
        enum class Role : uint8_t { Previous, Active, Shade };
        Role  role;
        float opacity;
    };
    const std::vector<DrawnLayer>& LastDrawn() const { return mDrawn; }

    // True on the thread that constructed the view.
    bool IsOwnerThread() const { return std::this_thread::get_id() == mOwner; }

private:
    struct LayerBinding
    {
        HexWorldView*              view = nullptr;
        const IHexWorldFieldOffer* offer = nullptr;
        uint32_t                   offerIndex = 0;
        Dia::Core::StringCRC       crc;
        void     Read(float* out, uint32_t count);
        uint64_t Version();
    };

    class DebugLayerImpl : public Dia::Debug::IVisualDebugger
    {
    public:
        explicit DebugLayerImpl(HexWorldView& view) : mView(view) {}
        Dia::Core::StringCRC GetLayerName() const override { return Dia::Core::StringCRC("hexworld.view"); }
        void Draw(Dia::Core::IDebugDraw& draw) override { mView.Draw(draw); }
    private:
        HexWorldView& mView;
    };

    struct DetailBinding
    {
        HexWorldView* view = nullptr;
        uint32_t      sourceIndex = 0;
        void Build(uint32_t cellIndex, Dia::CellLayers::CellDetailBuilder& out);
    };
    struct ExtraDetail
    {
        std::string                           name;
        Dia::CellLayers::CellDetailProviderFn fn;
    };
    struct OverlayBinding
    {
        HexWorldView*        view = nullptr;
        IHexWorldOverlay*    overlay = nullptr;
        Dia::Core::StringCRC crc;
        bool                 registered = false;
        void Draw(Dia::Core::IDebugDraw& draw, const void* selection);
    };

    class DrawTap;
    void   ScaleOverlayAlpha(bool on);   // applies the overlay alpha to the draw in progress (while an overlay draws)
    void   OnCellFieldRequest(Dia::Core::IDebugDraw& draw, const Dia::Core::CellFieldDrawRequest& request);
    void   ReleaseFade();
    void   ReleaseShade();
    void   ResetTransitionState();
    double NowMs() const;
    bool RegisterLayers();
    bool RegisterDetails();
    void UnregisterDetails();
    void RefreshDetailsIfActiveChanged();
    bool RegisterOverlay(OverlayBinding& b);
    void RegisterOverlays();
    void UnregisterOverlays();
    const OverlayBinding* FindOverlay(const char* id) const;
    void UnregisterLayers();
    Dia::CellLayers::CellPickerView PickerView() const;
    void FitCamera();
    GridDimensions TargetDims() const;
    int  FindLayerByCrc(Dia::Core::StringCRC crc) const;
    int  DefaultLayerIndex() const;
    bool LayerReady(int layerIndex, const char** reason) const;
    void CheckAvailability();
    void PublishMetrics();

    Deps                 mDeps;
    std::thread::id      mOwner;
    std::vector<HexWorldViewLayer> mLayers;     // the config's layers, picker order
    std::vector<LayerBinding>      mBindings;   // parallel to mLayers, stable addresses
    int                  mDefaultLayer = 0;

    SharedWorldHexGrid   mOwnGrid;              // used only when Deps::sharedGrid is null
    SharedWorldHexGrid&  mGrid;                 // re-emplaced in place: the registry keeps its address
    Dia::Core::UniquePtr<Dia::CellLayers::LayerUploader>         mUploader;
    Dia::Core::UniquePtr<Dia::CellLayers::CellLayerViewerDomain> mDomain;
    bool                 mLayersRegistered   = false;
    bool                 mCommandsRegistered = false;
    bool                 mDetailsRegistered  = false;
    std::vector<DetailBinding>                  mDetailBindings;  // one per offering source that has a config layer
    std::vector<uint32_t>                       mDetailSources;   // registration order, active layer's source first
    std::vector<ExtraDetail>                    mExtraDetails;
    Dia::Core::StringCRC                        mDetailActive;    // active layer the provider order was built for
    std::vector<float>                          mDetailScratch;
    std::vector<std::unique_ptr<OverlayBinding>> mOverlays;
    DebugLayerImpl       mDebugLayer{ *this };

    // Transition and shade.
    Dia::Core::UniquePtr<Dia::CellLayers::LayerUploader> mShadeUploader;  // holds the default (Relief) layer for the shade draw
    float    mTransitionMs = 0.0f;
    bool     mTerrainShade = false;
    float    mShadeStrength = 0.0f;
    float    mOverlayAlpha = 1.0f;
    DrawTap* mActiveTap = nullptr;                // the tap of the draw in progress (overlay alpha is applied through it)
    bool     mClockPaused = false;
    bool     mShadeHeld = false;
    bool     mFading = false;
    double   mFadeStartMs = 0.0;
    Dia::Core::CellFieldLayerHandle        mPrevHandle;      // view-owned CellField layer holding the previous upload
    Dia::Core::CellFieldDrawRequest        mPrevRequest;     // how the previous upload is drawn
    Dia::Core::CellFieldDrawRequest        mLastRequest;     // the viewer's request at the last draw
    std::vector<float>                     mLastValues;      // active layer's values at the last upload (the next fade's start)
    Dia::Core::StringCRC                   mFadeBase;        // active layer the fade state belongs to
    uint64_t                               mFadeUploads = 0;
    std::vector<DrawnLayer>                mDrawn;

    // Camera + input.
    WorldCameraController mCamera;
    bool  mNeedFit = true;
    float mFitW = 0.0f, mFitH = 0.0f;
    bool  mCameraSaved = false;
    float mSavedX = 0.0f, mSavedY = 0.0f, mSavedZoom = 1.0f;
    bool  mHavePrevMouse = false;
    float mPrevMouseX = 0.0f, mPrevMouseY = 0.0f;
    bool  mFirstPointerLogged = false;
    bool  mPrevLeft = false;
    bool  mPressedOffMap = false;

    // Upload tracking and fallback.
    uint64_t mSeenUploads = 0;
    uint32_t mUploadFrames = 0;
    uint32_t mMaxDropped = 0;
    std::atomic<uint32_t> mFallbacks{ 0 };
    uint32_t mGridGeneration = 1;

    // Observation.
    uint64_t mGuardedReads = 0;                  // offer reads refused by the size-mismatch guard
    std::atomic<bool> mNoLayers{ false };        // the config left nothing to show (Failing)
    std::atomic<bool> mActiveUnavailable{ false }; // the active layer fell back or is unavailable (Degraded)
    Dia::Observation::Metric::Counter* mUploadMetric = nullptr;
    Dia::Observation::Metric::Counter* mReadFailMetric = nullptr;
    Dia::Observation::Metric::Gauge*   mDroppedMetric = nullptr;
    uint32_t mPubUploads = 0;
    uint64_t mPubReadFailures = 0;
};

} // namespace HexWorld
} // namespace Draoi

#endif // DIA_DEBUG
