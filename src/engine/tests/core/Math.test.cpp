#include "starlight/math/Math.hh"

#include <gtest/gtest.h>

#include <limits>

namespace {

using namespace sl;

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

}  // namespace
