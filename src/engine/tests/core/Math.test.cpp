#include "starlight/math/Math.hh"

#include <gtest/gtest.h>

#include <limits>

#include "starlight/math/BoundingBox.hh"
#include "starlight/math/Segment3f.hh"

namespace {

using namespace sl;

TEST(Segment3f, ClipsPlaneHits) {
    const Segment3f ray{{0, 0, 0}, {0, 0, 2}};
    EXPECT_EQ(ray.intersectPlane({0, 0, 1}, {0, 0, 1}), Vec3f(0, 0, 1));
    EXPECT_FALSE(ray.intersectPlane({0, 0, 3}, {0, 0, 1}));
    EXPECT_FALSE(ray.intersectPlane({0, 0, 0}, {1, 0, 0}));
}

TEST(Math, ChecksEveryVectorElementForFiniteness) {
    constexpr auto infinity = std::numeric_limits<float>::infinity();
    constexpr auto nan = std::numeric_limits<double>::quiet_NaN();

    EXPECT_TRUE(isFinite(Vec2f{0.0f, -1.0f}));
    EXPECT_FALSE(isFinite(Vec2f{0.0f, infinity}));
    EXPECT_FALSE(isFinite(Vec3f{0.0f, -infinity, 1.0f}));
    EXPECT_FALSE(isFinite(glm::dvec4{0.0, 1.0, 2.0, nan}));

    Mat4f matrix{1.0f};
    EXPECT_TRUE(isFinite(matrix));
    matrix[3][3] = infinity;
    EXPECT_FALSE(isFinite(matrix));
}

TEST(BoundingBox, EmptyBoxIsIdentityForUnionAndTransform) {
    const BoundingBox empty;
    EXPECT_TRUE(empty.empty());
    const auto flat = BoundingBox::fromCenter({2, 1, 0}, {1, 2, 0});
    ASSERT_TRUE(flat);
    EXPECT_FALSE(flat->empty());
    EXPECT_EQ(empty.united(*flat).min, flat->min);
    EXPECT_EQ(flat->united(empty).max, flat->max);

    const auto transformedEmpty = empty.transformed(Mat4f{1});
    ASSERT_TRUE(transformedEmpty);
    EXPECT_TRUE(transformedEmpty->empty());
}

TEST(BoundingBox, EnclosesTransformedFlatBox) {
    const auto flat = BoundingBox::fromCenter({2, 1, 0}, {1, 2, 0});
    ASSERT_TRUE(flat);
    const auto transform =
        glm::translate(Mat4f{1}, Vec3f{3, 0, 0}) *
        glm::rotate(Mat4f{1}, glm::half_pi<f32>(), Vec3f{0, 0, 1}) *
        glm::scale(Mat4f{1}, Vec3f{2, 3, 1});

    const auto transformed = flat->transformed(transform);
    ASSERT_TRUE(transformed);
    constexpr f32 tolerance = 0.00001f;
    EXPECT_NEAR(transformed->center().x, 0, tolerance);
    EXPECT_NEAR(transformed->center().y, 4, tolerance);
    EXPECT_NEAR(transformed->halfExtents().x, 6, tolerance);
    EXPECT_NEAR(transformed->halfExtents().y, 2, tolerance);
    EXPECT_EQ(transformed->halfExtents().z, 0);
}

TEST(BoundingBox, RejectsNegativeHalfExtents) {
    const auto invalid = BoundingBox::fromCenter({}, {-1, 1, 1});
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code(), kc::ErrorCode::invalidArgument);
}

}  // namespace
