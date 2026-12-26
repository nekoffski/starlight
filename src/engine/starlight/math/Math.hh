#pragma once

#include <cmath>
#include <concepts>

#include "Glm.hh"

namespace sl {

using Vec2f = glm::vec2;
using Vec3f = glm::vec3;
using Vec4f = glm::vec4;

using Vec3d = glm::dvec3;
using Vec4d = glm::dvec4;

using Vec2i = glm::ivec2;
using Vec3i = glm::ivec3;
using Vec4i = glm::ivec4;

using Vec2u = glm::uvec2;
using Vec3u = glm::uvec3;
using Vec4u = glm::uvec4;

using Mat2f = glm::mat2;
using Mat3f = glm::mat3;
using Mat4f = glm::mat4;

using Mat3d = glm::dmat3;
using Mat4d = glm::dmat4;

using Quat = glm::quat;

template <glm::length_t size, std::floating_point T, glm::qualifier qualifier>
constexpr bool isFinite(const glm::vec<size, T, qualifier>& vector) {
    for (glm::length_t index = 0; index < size; ++index) {
        if (not std::isfinite(vector[index])) {
            return false;
        }
    }
    return true;
}

inline bool isFinite(const Mat4f& matrix) {
    for (int column = 0; column < matrix.length(); ++column) {
        if (not isFinite(matrix[column])) {
            return false;
        }
    }
    return true;
}

}  // namespace sl
