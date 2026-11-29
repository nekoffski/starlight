#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/geometry/Vertex.hh"

namespace {

TEST(Sphere, HasSmoothNormalsAClosedUvSeamAndOutwardWinding) {
    using namespace sl;

    constexpr u32 rings = 48;
    constexpr u32 segments = 64;
    constexpr u32 stride = segments + 1;
    const auto data = ProceduralGeometry::sphere();
    EXPECT_EQ(data.vertexLayout, Vertex3::layout());
    ASSERT_EQ(data.vertexCount, (rings + 1) * stride);
    ASSERT_EQ(data.indexCount, (rings - 1) * segments * 6);
    ASSERT_EQ(data.vertexData.size(), data.vertexCount * sizeof(Vertex3));
    ASSERT_EQ(data.indexData.size(), data.indexCount * sizeof(u32));

    std::vector<Vertex3> vertices(data.vertexCount);
    std::vector<u32> indices(data.indexCount);
    std::memcpy(
        vertices.data(), data.vertexData.data(), data.vertexData.size()
    );
    std::memcpy(indices.data(), data.indexData.data(), data.indexData.size());
    for (const auto& vertex : vertices) {
        EXPECT_FLOAT_EQ(glm::length(vertex.position), 1.0f);
        EXPECT_EQ(vertex.normal, vertex.position);
    }
    for (u32 ring = 0; ring <= rings; ++ring) {
        const auto& first = vertices[ring * stride];
        const auto& last = vertices[ring * stride + segments];
        EXPECT_NEAR(glm::distance(first.position, last.position), 0.0f, 1e-6f);
        EXPECT_FLOAT_EQ(first.texCoord.x, 0.0f);
        EXPECT_FLOAT_EQ(last.texCoord.x, 1.0f);
        EXPECT_FLOAT_EQ(first.texCoord.y, last.texCoord.y);
    }

    for (const auto index : indices) {
        ASSERT_LT(index, vertices.size());
    }
    for (u64 i = 0; i < indices.size(); i += 3) {
        const auto a = vertices[indices[i]].position;
        const auto b = vertices[indices[i + 1]].position;
        const auto c = vertices[indices[i + 2]].position;
        EXPECT_GT(glm::dot(glm::cross(b - a, c - a), a), 0.0f);
    }
}

}  // namespace
