#pragma once

#include "DiaCamera3D/Camera3D.h"
#include "DiaMaths/Matrix/Matrix44.h"
#include "DiaMaths/Vector/Vector2D.h"
#include "DiaMaths/Vector/Vector3D.h"
#include "DiaGeometry3D/Shapes/Frustum.h"

namespace Dia::Camera3D
{
    class ViewportTransform3D
    {
    public:
        // windowSize drives aspect ratio for Perspective cameras.
        ViewportTransform3D(const Camera3D& camera, Dia::Maths::Vector2D windowSize);

        // Build from raw matrices (e.g. a Dia::Graphics3D::Camera3D's view/projection, which
        // DiaCamera3D cannot depend on). Same conventions as above: row-major, GL [-1,1] depth,
        // screen pixels y-down with origin top-left.
        ViewportTransform3D(const Dia::Maths::Matrix44& view,
                            const Dia::Maths::Matrix44& projection,
                            Dia::Maths::Vector2D windowSize);

        // Project world point to screen pixel. Returns false if behind the camera (w <= 0).
        bool WorldToScreen(Dia::Maths::Vector3D world,
                           Dia::Maths::Vector2D& outScreen) const;

        // Like WorldToScreen, but also returns false when the point lies outside the clip
        // volume (|x|,|y|,|z| <= w, GL [-1,1] depth), i.e. off-screen or nearer/farther than
        // the near/far planes. Use for UI labels/tooltips anchored to world points.
        // WorldToScreen only rejects points behind the camera (w <= 0).
        bool WorldToScreenVisible(Dia::Maths::Vector3D world,
                                  Dia::Maths::Vector2D& outScreen) const;

        // Unproject screen pixel to world-space ray (normalised direction).
        void ScreenToWorldRay(Dia::Maths::Vector2D screen,
                              Dia::Maths::Vector3D& outOrigin,
                              Dia::Maths::Vector3D& outDirection) const;

        // Extract view frustum (useful for culling callers — e.g. DiaScene3D).
        Dia::Geometry3D::Frustum ExtractFrustum() const;

        const Dia::Maths::Matrix44& GetViewMatrix()       const;
        const Dia::Maths::Matrix44& GetProjectionMatrix() const;

    private:
        // Shared projection: returns false if w <= 0; outInClip reports clip-volume containment.
        bool Project(Dia::Maths::Vector3D world, Dia::Maths::Vector2D& outScreen, bool& outInClip) const;

        Dia::Maths::Matrix44 mViewMatrix;
        Dia::Maths::Matrix44 mProjectionMatrix;
        Dia::Maths::Vector2D mWindowSize;
    };
}
