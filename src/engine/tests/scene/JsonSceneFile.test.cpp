#include <gtest/gtest.h>

#include <kcore/Random.hh>
#include <kcore/io/FileSystem.hh>

#include "starlight/scene/files/SceneFileFormat.hh"

namespace {

using namespace sl;
using namespace sl::details;

class JsonSceneFile : public testing::Test {
   protected:
    const kc::FileSystem fs;
    const kc::Path root =
        kc::Path::join(kc::Path::cwd(), kc::RandomEngine::get().uuid());
    const kc::Path path = kc::Path::join(root, "scene.scene");

    void SetUp() override { ASSERT_TRUE(fs.createDirectoryNew(root)); }
    void TearDown() override { EXPECT_TRUE(fs.removeAll(root)); }
};

TEST_F(JsonSceneFile, SelectsLastExtensionAndChecksInput) {
    for (const auto* unsupported : {"scene", "x.scene.txt"}) {
        const auto rejected = SceneFileFormat::forPath(unsupported);
        ASSERT_FALSE(rejected) << unsupported;
        EXPECT_EQ(rejected.error().code(), kc::ErrorCode::invalidArgument);
    }

    const auto format = SceneFileFormat::forPath("x.SCENE");
    ASSERT_TRUE(format);
    const Str invalid[] = {
        "{", Str{"{}\0bad", 6}, Str(100, '[') + Str(100, ']'),
        R"({"child":{"x":1,"x":2}})"
    };
    for (const auto& bytes : invalid) {
        const auto rejected = format->decode(bytes);
        ASSERT_FALSE(rejected) << bytes;
        EXPECT_EQ(rejected.error().code(), kc::ErrorCode::jsonParsingError);
    }
    EXPECT_TRUE(format->decode(R"([{"x":1},{"x":2}])"));
}

TEST_F(JsonSceneFile, PreservesPrecisionAndOriginalOnFailure) {
    const auto format = SceneFileFormat::forPath(path);
    ASSERT_TRUE(format);
    constexpr f64 number = 0.1234567890123456;
    ASSERT_TRUE(format->write(path, number, SceneWriteMode::createNew));

    const auto invalid =
        format->write(path, Str{"\xff"}, SceneWriteMode::replace);
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code(), kc::ErrorCode::invalidArgument);
    const auto read = format->read(path);
    ASSERT_TRUE(read);
    EXPECT_EQ(std::get<f64>(*read), number);

    ASSERT_TRUE(fs.remove(path));
    const auto missing = format->write(
        kc::Path::join(path, "missing.scene"), number, SceneWriteMode::replace
    );
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code(), kc::ErrorCode::fileSystemError);
}

}  // namespace
