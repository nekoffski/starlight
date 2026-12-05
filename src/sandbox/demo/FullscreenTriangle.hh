#pragma once

#include <cstddef>

#include "starlight/geometry/GeometryDataBuilder.hh"

namespace sl::sandbox {

inline GeometryData fullscreenTriangle() {
    struct Vertex {
        Vec2f position;

        static VertexLayout layout() {
            return {
                .stride = sizeof(Vertex),
                .attributes = {
                    {0, ValueType::f32_2x1, offsetof(Vertex, position)}
                },
            };
        }
    };

    return GeometryDataBuilder<Vertex>{}
        .addVertex(Vec2f{-1.0f, -1.0f})
        .addVertex(Vec2f{3.0f, -1.0f})
        .addVertex(Vec2f{-1.0f, 3.0f})
        .addIndices({0, 1, 2})
        .build();
}

}  // namespace sl::sandbox
