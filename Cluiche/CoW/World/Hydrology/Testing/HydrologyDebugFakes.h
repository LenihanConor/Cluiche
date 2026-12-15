#pragma once

#include <DiaCellLayers/Testing/FakeDebugDraw.h>

#include <vector>

namespace CoW::Hydrology {

// IDebugDraw that records Rect2D requests (FakeDebugDraw records lines only). A fill has alpha > 0 on the fill colour;
// an outline-only rect is requested with a fully transparent fill.
struct RectRecordingDraw : public Dia::CellLayers::Testing::FakeDebugDraw
{
    struct Rect { Dia::Maths::Vector2D min; Dia::Maths::Vector2D max; Dia::Core::RGBA outline; Dia::Core::RGBA fill; };
    std::vector<Rect> rects;

    void RequestDrawRect(const Dia::Maths::Vector2D& mn, const Dia::Maths::Vector2D& mx, Dia::Core::RGBA outline,
                         Dia::Core::RGBA fill) override
    {
        rects.push_back({ mn, mx, outline, fill });
    }
    uint32_t Fills() const { uint32_t n = 0; for (const Rect& r : rects) { n += r.fill.A() > 0 ? 1u : 0u; } return n; }
    uint32_t Outlines() const { return static_cast<uint32_t>(rects.size()) - Fills(); }
};

} // namespace CoW::Hydrology
