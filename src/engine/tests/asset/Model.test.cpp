#include "starlight/asset/Model.hh"

#include <gtest/gtest.h>

#include <limits>
#include <type_traits>
#include <utility>

namespace {

using namespace sl;

template <typename Asset, typename... Args>
concept AllowsUnguardedConstruction =
    requires { Asset(std::declval<Args>()..., {}); };

static_assert(not AllowsUnguardedConstruction<Model, std::vector<ModelNode>>);
static_assert(not AllowsUnguardedConstruction<Mesh, std::vector<MeshPart>>);
static_assert(not AllowsUnguardedConstruction<
              Material, MaterialDescription, ShaderParameters>);
static_assert(not std::is_trivially_copyable_v<FactoryGuard<Model>>);

TEST(Model, CopiesParentFirstNodesAndAllowsGroupingNodesAndMultipleRoots) {
    std::vector<ModelNode> nodes{
        {.name = "root"},
        {.name = "child", .parent = 0},
        {.name = "another root"},
    };
    const auto model = Model::create(nodes);
    ASSERT_TRUE(model);
    nodes.clear();
    ASSERT_EQ((*model)->nodes().size(), 3);
    EXPECT_EQ((*model)->nodes()[1].parent, 0);
    EXPECT_EQ((*model)->nodes()[1].name, "child");
    EXPECT_FALSE((*model)->nodes()[2].parent);
    EXPECT_FALSE((*model)->nodes()[0].mesh);
    EXPECT_TRUE((*model)->bounds().empty());
}

TEST(Model, RejectsEmptyAndInvalidParentLinks) {
    EXPECT_FALSE(Model::create({}));
    EXPECT_FALSE(Model::create({{.parent = 0}}));
    EXPECT_FALSE(Model::create({{.parent = 1}, {}}));
    EXPECT_FALSE(Model::create({{}, {.parent = 1}}));
    EXPECT_FALSE(Model::create({{}, {.parent = 99}}));
    EXPECT_FALSE(Model::create({{.parent = 1}, {.parent = 0}}));
}

TEST(Model, RejectsNonfiniteNodeMatrices) {
    for (const auto value :
         {std::numeric_limits<f32>::quiet_NaN(),
          std::numeric_limits<f32>::infinity()}) {
        ModelNode node;
        node.localToParent[3][0] = value;
        const auto model = Model::create({node});
        ASSERT_FALSE(model);
        EXPECT_EQ(model.error().code(), kc::ErrorCode::invalidArgument);
    }
}

}  // namespace
