// Test fake: an overlay that records Draw calls. Ships with the library (no gtest dependency).
// Spec: docs/specs/features/draoi/extract-hexworld-view.md
#pragma once

#include <DraoiHexWorld/IHexWorldOverlay.h>

namespace Draoi
{
namespace HexWorld
{

class FakeHexWorldOverlay : public IHexWorldOverlay
{
public:
    FakeHexWorldOverlay(const char* id, const char* label, bool defaultEnabled, bool available)
        : mId(id), mLabel(label), mDefaultEnabled(defaultEnabled), mAvailable(available) {}

    void     SetAvailable(bool a) { mAvailable = a; }
    uint32_t DrawCount() const { return mDrawCount; }
    const OverlaySelection& LastSelection() const { return mLast; }

    const char* Id() const override { return mId; }
    const char* Label() const override { return mLabel; }
    bool        DefaultEnabled() const override { return mDefaultEnabled; }
    bool        Available() const override { return mAvailable; }
    void        Draw(Dia::Core::IDebugDraw&, const OverlaySelection& selection) override
    {
        ++mDrawCount;
        mLast = selection;
    }

    // IDebugDraw that discards everything, for tests that only care that Draw was called.
    static Dia::Core::IDebugDraw& NullDraw()
    {
        static NullDebugDraw sNull;
        return sNull;
    }

private:
    class NullDebugDraw : public Dia::Core::IDebugDraw
    {
    public:
        using Dia::Core::IDebugDraw::RequestDraw;
        using Dia::Core::IDebugDraw::RequestDrawRect;
        void RequestDraw(const Dia::Maths::Vector2D&, float, Dia::Core::RGBA, Dia::Core::RGBA) override {}
        void RequestDraw(const Dia::Maths::Vector2D&, const Dia::Maths::Vector2D&, Dia::Core::RGBA) override {}
        void RequestDrawPoint(const Dia::Maths::Vector2D&, Dia::Core::RGBA) override {}
        void RequestDrawRect(const Dia::Maths::Vector2D&, const Dia::Maths::Vector2D&, Dia::Core::RGBA, Dia::Core::RGBA) override {}
        void RequestDrawArc(const Dia::Maths::Vector2D&, float, float, float, Dia::Core::RGBA) override {}
        void RequestDrawRay(const Dia::Maths::Vector2D&, const Dia::Maths::Vector2D&, float, Dia::Core::RGBA) override {}
        void RequestDraw(const Dia::Maths::Vector2D&, const Dia::Maths::Vector2D&, const Dia::Maths::Vector2D&, Dia::Core::RGBA, Dia::Core::RGBA) override {}
        void RequestDrawText(const Dia::Maths::Vector2D&, const char*, float, Dia::Core::RGBA) override {}
        void RequestDrawLine3D(const Dia::Maths::Vector3D&, const Dia::Maths::Vector3D&, Dia::Core::RGBA) override {}
        void RequestDrawRay3D(const Dia::Maths::Vector3D&, const Dia::Maths::Vector3D&, float, Dia::Core::RGBA) override {}
        void RequestDrawBox3D(const Dia::Maths::Vector3D&, const Dia::Maths::Vector3D&, Dia::Core::RGBA) override {}
        void RequestDrawSphere3D(const Dia::Maths::Vector3D&, float, Dia::Core::RGBA) override {}
        void RequestDrawArrow3D(const Dia::Maths::Vector3D&, const Dia::Maths::Vector3D&, float, float, Dia::Core::RGBA) override {}
        uint32_t DroppedCount() const override { return 0; }
        const Dia::Maths::Vector2D& GetMousePixel() const override { return mMouse; }
    private:
        Dia::Maths::Vector2D mMouse{};
    };

    const char*      mId;
    const char*      mLabel;
    bool             mDefaultEnabled;
    bool             mAvailable;
    uint32_t         mDrawCount = 0;
    OverlaySelection mLast{ false, 0 };
};

} // namespace HexWorld
} // namespace Draoi
