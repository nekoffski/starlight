#include "viewport/GizmoDrag.hh"

#include <gtest/gtest.h>

namespace sl::editor {

TEST(GizmoDrag, MovesAlongChosenBasisAndPreservesScaleSigns) {
    const auto view = ViewportCamera{}.projection({800, 600}, {800, 600});
    ASSERT_TRUE(view);
    const TransformValues start{
        .rotationDegrees = {0, 0, 90}, .scale = {-1, 2, 3}
    };

    for (auto space : {GizmoSpace::world, GizmoSpace::local}) {
        const auto layout =
            GizmoLayout::make(start, *view, GizmoMode::move, space);
        const auto axis = layout.basis[0];
        const auto press = view->project(axis * layout.radius);
        const auto end = view->project(axis * layout.radius * 2.f);
        ASSERT_TRUE(press);
        ASSERT_TRUE(end);

        auto drag = GizmoDrag::begin(
            layout, {HandleKind::axis, 0}, start, *view, *press
        );
        ASSERT_TRUE(drag);
        const auto moved = drag->update(*end, start);
        ASSERT_TRUE(moved);
        EXPECT_LT(glm::length(moved->position - axis * layout.radius), .02f);
        EXPECT_FALSE(drag->update({-1, -1}, *moved));
        EXPECT_EQ(drag->update(*press, *moved), start);
    }

    const auto scale =
        GizmoLayout::make(start, *view, GizmoMode::scale, GizmoSpace::world);
    auto drag = GizmoDrag::begin(
        scale, {HandleKind::uniform, 0}, start, *view, scale.center
    );
    ASSERT_TRUE(drag);
    const auto scaled = drag->update(scale.center - Vec2f{0, 30}, start);
    ASSERT_TRUE(scaled);
    EXPECT_LT(scaled->scale.x, -1);
    EXPECT_EQ(scaled->scale.y, -2 * scaled->scale.x);
}

TEST(GizmoDrag, SolvesPlanesAndOrientedRingsFromTheOriginalPose) {
    const auto view = ViewportCamera{}.projection({800, 600}, {1200, 900});
    ASSERT_TRUE(view);
    const TransformValues start{
        .rotationDegrees = {25, 40, 30}, .scale = {1, -2, 3}
    };

    for (auto space : {GizmoSpace::world, GizmoSpace::local}) {
        const auto layout =
            GizmoLayout::make(start, *view, GizmoMode::rotate, space);
        const auto x = layout.basis[0] * layout.radius;
        const auto y = layout.basis[1] * layout.radius;

        const auto ringStart = view->project(x);
        const auto ringEnd = view->project(y);
        ASSERT_TRUE(ringStart);
        ASSERT_TRUE(ringEnd);

        auto ring = GizmoDrag::begin(
            layout, {HandleKind::ring, 2}, start, *view, *ringStart
        );
        ASSERT_TRUE(ring);
        const auto turned = ring->update(*ringEnd, start);
        ASSERT_TRUE(turned);
        EXPECT_EQ(turned->scale, start.scale);

        const auto basis =
            GizmoLayout::make(
                *turned, *view, GizmoMode::rotate, GizmoSpace::local
            )
                .basis;
        const auto original =
            GizmoLayout::make(
                start, *view, GizmoMode::rotate, GizmoSpace::local
            )
                .basis;
        const Mat3f delta{
            glm::rotate(Mat4f{1}, glm::half_pi<f32>(), Vec3f{0, 0, 1})
        };
        const auto expected =
            space == GizmoSpace::world ? delta * original : original * delta;
        for (int i = 0; i < 3; i++) {
            EXPECT_LT(glm::length(basis[i] - expected[i]), .025f);
        }

        const auto planeStart = view->project(.2f * x);
        const auto planeEnd = view->project(.4f * x + .3f * y);
        ASSERT_TRUE(planeStart);
        ASSERT_TRUE(planeEnd);

        auto plane = GizmoDrag::begin(
            layout, {HandleKind::plane, 2}, start, *view, *planeStart
        );
        ASSERT_TRUE(plane);
        const auto moved = plane->update(*planeEnd, start);
        ASSERT_TRUE(moved);
        EXPECT_LT(glm::length(moved->position - (.2f * x + .3f * y)), .01f);
    }
}

}  // namespace sl::editor
