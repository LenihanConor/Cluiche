////////////////////////////////////////////////////////////////////////////////
// Filename: Canvas.h
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaGraphics/Interface/ICanvas.h>
#include <DiaWindow/SystemHandle.h>
#include <DiaMaths/Vector/Vector2D.h>
#include <DiaBgfx/Renderers/CellFieldObservation.h>

namespace Dia { namespace UI { class IUIRenderOverlay; } }
namespace Dia { namespace Graphics { class CellFieldRegistry; } }

namespace Dia
{
    namespace Bgfx
    {
        class FrameCaptureRingBuffer;
        class ShaderProgram;
        class SpriteRenderer;
        class DebugRenderer;
        class UIOverlayRenderer;
        class CellFieldRenderer;
        struct CellFieldRendererStats;

        enum class RendererType : unsigned char
        {
            Direct3D11 = 0,
            Direct3D12 = 1,
            Vulkan     = 2
        };

        struct CanvasSettings : public Dia::Graphics::ICanvas::Settings
        {
            CanvasSettings();

            RendererType         rendererType;
            Dia::Maths::Vector2D initialSize;
            const char*          cookedShaderRoot;  // e.g. "Cluiche/out/cluichetest/shaders"
        };

        // Implements ICanvas using bgfx. Owns three sub-renderers and three
        // ShaderProgram instances. Call AttachToNativeWindow before Initialize.
        // Per RB-004: implements ICanvas only — not IWindow or IInputSource.
        //
        // Threading: bgfx requires all API calls from the thread that called
        // bgfx::init(). Initialize() stores settings; actual bgfx::init() is
        // deferred to the first StartFrame() call (which runs on RenderPU).
        class Canvas : public Dia::Graphics::ICanvas
        {
        public:
            Canvas();
            ~Canvas() override;

            // Must be called BEFORE Initialize. Caller supplies the native window handle (HWND on Windows).
            void AttachToNativeWindow(Dia::Window::SystemHandle hwnd,
                                     const Dia::Maths::Vector2D& size);

            // ICanvas
            void Initialize(const Dia::Graphics::ICanvas::Settings& settings) override;
            void Shutdown() override;
            void SetCanvasSize(const Dia::Maths::Vector2D& size) override;
            void StartFrame(const Dia::Graphics::FrameData& nextFrame) override;
            void ProcessFrame(const Dia::Graphics::FrameData& nextFrame) override;
            void EndFrame(const Dia::Graphics::FrameData& nextFrame) override;
            Dia::Graphics::FrameCaptureToken RequestFrameCapture() override;
            Dia::Graphics::FrameCaptureResult PollFrameCapture(const Dia::Graphics::FrameCaptureToken& token) override;
            void ReleaseFrameCapture(const Dia::Graphics::FrameCaptureToken& token) override;

            Dia::UI::IUIRenderOverlay* GetUIRenderOverlay();

            // Optional. Must be called before the first StartFrame (DeferredInit). The registry is
            // borrowed (owner outlives the Canvas). With none set, no CellField renderer is created.
            void SetCellFieldRegistry(Dia::Graphics::CellFieldRegistry* registry);
            Dia::Graphics::CellFieldRegistry* GetCellFieldRegistry() const { return mCellFieldRegistry; }
            bool HasCellFieldRenderer() const { return mCellFieldRenderer != nullptr; }
            // Metric primitives the CellField stats are published to each rendered frame (render thread).
            // Optional; call before the first frame. Health is published regardless.
            void SetCellFieldMetrics(const CellFieldMetrics& metrics);
            // Healthy / Degraded / Failing for CellField (see CellFieldObservation). The caller registers
            // it with the HealthRegistry and must unregister it before destroying the Canvas.
            Dia::Observation::Health::HealthReporterBase& GetCellFieldHealthReporter() { return mCellFieldObservation.GetHealthReporter(); }
            // Render thread. False (and zeroed stats) when there is no CellField renderer.
            bool GetCellFieldRendererStats(CellFieldRendererStats& outStats) const;

            // Optional dynamic-texture update counter (borrowed; must outlive the Canvas). Every successful
            // per-frame texture Update in the UI overlay and CellField renderers increments it (render thread).
            // May be set before or after the renderers exist: existing renderers get it now, later ones on creation.
            // Canvas3D wires its own bgfx.dyn_tex_updates_per_frame counter here. Null counts nothing.
            void SetDynTexUpdateCounter(uint32_t* counter);
            uint32_t* GetDynTexUpdateCounterTarget() const { return mDynTexUpdateCounter; }

            unsigned short GetImGuiViewId() const { return kImGuiViewId; }
            bool IsInitialised() const { return mInitialised; }

        protected:
            const char*                  GetShaderRoot()   const { return mShaderRoot; }
            RendererType                 GetRendererType() const { return mRendererType; }
            const Dia::Maths::Vector2D&  GetCanvasSize()   const { return mSize; }

            // Called with the return value of each bgfx::frame() issued by EndFrame. Default no-op;
            // Canvas3D forwards it to its scene RenderTarget for async readback tickets.
            virtual void OnBgfxFrameSubmitted(uint32_t /*frameNumber*/) {}

            // View IDs for 2D passes. Canvas3D (when present) owns 0–3 and places
            // all 3D rendering before these so ImGui at kImGuiViewId renders last.
            static constexpr unsigned short kEntityViewId = 4;
            static constexpr unsigned short kDebugViewId  = 5;
            static constexpr unsigned short kUIViewId     = 6;
            static constexpr unsigned short kImGuiViewId  = 7;
            // CellField view (8) is ordered between entity and debug via bgfx::setViewOrder.
            static constexpr unsigned short kCellFieldViewId = 8;

        private:
            void DeferredInit();
            void PropagateCanvasSize();

            Dia::Window::SystemHandle mHwnd;
            Dia::Maths::Vector2D      mSize;
            RendererType              mRendererType;
            bool                      mInitialised;
            bool                      mConfigured;

            const char*               mShaderRoot;

            ShaderProgram*     mSpriteProgram;    // owned
            ShaderProgram*     mDebugProgram;     // owned
            ShaderProgram*     mUIProgram;        // owned
            ShaderProgram*     mCellFieldProgram; // owned (only when a registry is set)

            SpriteRenderer*    mSpriteRenderer;   // owned
            DebugRenderer*     mDebugRenderer;    // owned
            UIOverlayRenderer* mUIOverlayRenderer; // owned
            CellFieldRenderer* mCellFieldRenderer; // owned (only when a registry is set)
            Dia::Graphics::CellFieldRegistry* mCellFieldRegistry; // borrowed
            CellFieldObservation mCellFieldObservation;

            FrameCaptureRingBuffer* mCaptureRingBuffer; // owned
            uint32_t*               mDynTexUpdateCounter; // borrowed

            Canvas(const Canvas&) = delete;
            Canvas& operator=(const Canvas&) = delete;
        };

    } // namespace Bgfx
} // namespace Dia
