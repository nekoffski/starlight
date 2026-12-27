#pragma once

#include <vector>

#include "ViewportCamera.hh"
#include "starlight/scene/TransformValues.hh"

namespace sl::editor {

enum class GizmoMode { move, rotate, scale };

enum class GizmoSpace { world, local };

enum class HandleKind { axis, plane, ring, uniform };

struct GizmoHandle {
    bool operator==(const GizmoHandle&) const = default;

    HandleKind kind;
    int axis;
};

struct GizmoTriangle {
    Vec2f a, b, c;
    Vec4f color;
    GizmoHandle handle;
};

struct GizmoLayout {
    static GizmoLayout make(
        const TransformValues& values, const ViewportProjection& projection,
        GizmoMode mode, GizmoSpace space
    );
    Opt<GizmoHandle> hitTest(Vec2f point) const;

    GizmoMode mode{GizmoMode::move};
    Vec2f size{};
    Vec2f center{};
    Mat3f basis{1};
    f32 radius{};
    std::vector<GizmoTriangle> triangles;

   private:
    void line(GizmoHandle handle, Vec2f a, Vec2f b, f32 width);
    void triangle(GizmoHandle handle, Vec2f a, Vec2f b, Vec2f c);
};

}  // namespace sl::editor
