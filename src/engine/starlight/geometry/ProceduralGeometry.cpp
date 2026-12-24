#include "ProceduralGeometry.hh"

#include <array>
#include <cmath>
#include <cstddef>
#include <glm/gtc/constants.hpp>

#include "GeometryDataBuilder.hh"
#include "Vertex.hh"

namespace sl {

ProceduralGeometry::PrimitiveGenerator ProceduralGeometry::generatorFor(
    PrimitiveShape shape
) {
    switch (shape) {
        case PrimitiveShape::cube:
            return &ProceduralGeometry::cube;
        case PrimitiveShape::sphere:
            return &ProceduralGeometry::sphere;
    }
    return nullptr;
}

bool ProceduralGeometry::supportsPrimitive(PrimitiveShape shape) {
    return generatorFor(shape) != nullptr;
}

Result<GeometryData> ProceduralGeometry::primitive(PrimitiveShape shape) {
    const auto generate = generatorFor(shape);
    if (not generate) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown primitive shape"
        );
    }
    return generate();
}

GeometryData ProceduralGeometry::cube() {
    struct Face {
        Vec3f normal;
        Vec3f right;
        Vec3f up;
    };
    const std::array faces{
        Face{{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},
        Face{{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        Face{{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},
        Face{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        Face{{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},
        Face{{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
    };
    const std::array textureCoordinates{
        Vec2f{0, 0}, Vec2f{1, 0}, Vec2f{1, 1}, Vec2f{0, 1}
    };
    GeometryDataBuilder<Vertex3> builder;
    u32 firstVertex = 0;
    for (const auto& face : faces) {
        for (const auto uv : textureCoordinates) {
            const auto position = face.normal * 0.5f +
                                  face.right * (uv.x - 0.5f) +
                                  face.up * (uv.y - 0.5f);
            builder.addVertex(position, face.normal, uv);
        }
        builder.addIndices(
            {firstVertex, firstVertex + 1, firstVertex + 2, firstVertex,
             firstVertex + 2, firstVertex + 3}
        );
        firstVertex += textureCoordinates.size();
    }
    return builder.build();
}

GeometryData ProceduralGeometry::wireCube() {
    constexpr u32 axisCount = Vec3f::length();
    constexpr u32 cornerCount = 1u << axisCount;
    constexpr f32 halfSize = 0.5f;

    GeometryDataBuilder<Vertex3> builder;
    for (u32 corner = 0; corner < cornerCount; ++corner) {
        const Vec3f position{
            corner & 1u ? halfSize : -halfSize,
            corner & 2u ? halfSize : -halfSize,
            corner & 4u ? halfSize : -halfSize,
        };
        builder.addVertex(position, Vec3f{0}, Vec2f{0});

        // Connect each unset axis bit once to enumerate the twelve edges.
        for (u32 axis = 0; axis < axisCount; ++axis) {
            const u32 bit = 1u << axis;
            if (not(corner & bit)) {
                builder.addIndex(corner).addIndex(corner | bit);
            }
        }
    }

    auto data = builder.build();
    data.topology = PrimitiveTopology::lines;
    return data;
}

GeometryData ProceduralGeometry::sphere() {
    constexpr u32 rings = 48;
    constexpr u32 segments = 64;
    constexpr u32 stride = segments + 1;
    GeometryDataBuilder<Vertex3> builder;

    for (u32 ring = 0; ring <= rings; ++ring) {
        const f32 v = f32(ring) / rings;
        const f32 latitude = glm::pi<f32>() * v;
        const f32 radius = std::sin(latitude);
        const f32 height = std::cos(latitude);
        for (u32 segment = 0; segment <= segments; ++segment) {
            const f32 u = f32(segment) / segments;
            const f32 longitude = glm::two_pi<f32>() * u;
            const Vec3f normal{
                radius * std::cos(longitude), height,
                radius * std::sin(longitude)
            };
            builder.addVertex(normal, normal, Vec2f{u, v});
        }
    }

    for (u32 ring = 0; ring < rings; ++ring) {
        for (u32 segment = 0; segment < segments; ++segment) {
            const u32 top = ring * stride + segment;
            const u32 bottom = top + stride;
            // Polar rows share a point, so each wedge needs one cap triangle.
            if (ring != 0) {
                builder.addIndex(top).addIndex(top + 1).addIndex(bottom);
            }
            if (ring + 1 != rings) {
                builder.addIndex(top + 1).addIndex(bottom + 1).addIndex(bottom);
            }
        }
    }
    return builder.build();
}

GeometryData ProceduralGeometry::fullscreenTriangle() {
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

}  // namespace sl
