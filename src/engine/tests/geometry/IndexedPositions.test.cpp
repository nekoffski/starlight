#include "starlight/geometry/IndexedPositions.hh"

#include <gtest/gtest.h>

#include "starlight/geometry/GeometryBounds.hh"
#include "starlight/geometry/GeometryDataBuilder.hh"
#include "starlight/geometry/ProceduralGeometry.hh"
#include "starlight/geometry/Vertex.hh"

namespace sl {

TEST(BoundingBox, RaycastClipsToClosedSlabsAndFiniteSegment) {
    constexpr BoundingBox box{{-1, -1, 0}, {1, 1, 1}};
    constexpr Segment3f grazing{{1, 1, 2}, {1, 1, -2}};
    constexpr auto hit = box.raycast(grazing);
    static_assert(hit && hit->fraction == 0.25f);
    static_assert(not box.raycast({{1, 1, 2}, {1, 1, 2}}));
    const auto inside = box.raycast({{0, 0, 0}, {0, 0, 2}});
    ASSERT_TRUE(inside);
    EXPECT_EQ(inside->fraction, 0);
    const auto endpoint = box.raycast({{0, 0, 2}, {0, 0, 1}});
    ASSERT_TRUE(endpoint);
    EXPECT_EQ(endpoint->fraction, 1);
    EXPECT_FALSE(box.raycast({{2, 0, 2}, {2, 0, -2}}));
    EXPECT_FALSE(box.raycast({{0, 0, 3}, {0, 0, 2}}));
    EXPECT_FALSE(BoundingBox{}.raycast(grazing));
}

TEST(
    IndexedPositions, RetainsLinesAndRejectsTriangleQueriesEvenForAlignedRanges
) {
    auto data = ProceduralGeometry::wireCube();
    const auto lines = IndexedPositions::create(data);
    ASSERT_TRUE(lines);
    EXPECT_EQ(lines->indexCount(), data.indexCount);
    EXPECT_EQ(lines->bounds().min, Vec3f{-0.5f});
    EXPECT_EQ(lines->bounds().max, Vec3f{0.5f});
    const Segment3f segment{{0, 0, 1}, {0, 0, -1}};
    const auto query = lines->prepareQuery(segment, Mat4f{1}, IndexRange{0, 6});
    ASSERT_FALSE(query);
    EXPECT_EQ(query.error().code(), kc::ErrorCode::invalidArgument);

    data.indexData.resize(3 * sizeof(u32));
    data.indexCount = 3;
    EXPECT_FALSE(IndexedPositions::create(data));
}

TEST(IndexedPositions, MatchesBoundsAndRejectsMalformedBytes) {
    auto data = ProceduralGeometry::fullscreenTriangle();
    const auto positions = IndexedPositions::create(data);
    ASSERT_TRUE(positions);
    const auto box = GeometryBounds::calculate(data);
    ASSERT_TRUE(box);
    EXPECT_EQ(positions->bounds().min, box->min);
    EXPECT_EQ(positions->bounds().max, box->max);

    data.indexData.pop_back();
    EXPECT_FALSE(IndexedPositions::create(data));
    EXPECT_FALSE(GeometryBounds::calculate(data));
}

TEST(IndexedPositions, ReturnsTheClosestDrawnTriangle) {
    const auto data = GeometryDataBuilder<Vertex3>{}
                          .addVertex(Vec3f{0}, Vec3f{1})
                          .addVertex(Vec3f{1, 0, 0}, Vec3f{1})
                          .addVertex(Vec3f{0, 1, 0}, Vec3f{1})
                          .addVertex(Vec3f{20}, Vec3f{1})
                          .addIndices({0, 0, 0, 0, 1, 2})
                          .build();
    const auto positions = IndexedPositions::create(data);
    ASSERT_TRUE(positions);
    EXPECT_EQ(positions->bounds().max, Vec3f(1, 1, 0));

    const Segment3f segment{{-0.25f, 0.25f, 1}, {-0.25f, 0.25f, -1}};
    Mat4f matrix{1};
    matrix[0].x = -2;
    const auto degenerate =
        positions->prepareQuery(segment, matrix, IndexRange{0, 3});
    ASSERT_TRUE(degenerate);
    EXPECT_FALSE(degenerate->closestHit());

    const auto drawn =
        positions->prepareQuery(segment, matrix, IndexRange{3, 3});
    ASSERT_TRUE(drawn);
    const auto hit = drawn->closestHit();
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->fraction, 0.5f);
    EXPECT_EQ(hit->firstIndex, 3u);
    EXPECT_FALSE(positions->prepareQuery(segment, matrix, IndexRange{1, 3}));
    EXPECT_FALSE(positions->prepareQuery({}, matrix));
    const auto whole = positions->prepareQuery(segment, matrix);
    ASSERT_TRUE(whole);
    ASSERT_TRUE(whole->closestHit());
    EXPECT_EQ(whole->closestHit()->firstIndex, 3u);
}

}  // namespace sl
