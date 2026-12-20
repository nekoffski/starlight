#include <gtest/gtest.h>

#include <filesystem>
#include <kcore/Random.hh>

#include "starlight/scene/files/SceneFileFormat.hh"

namespace {

using namespace sl;
using namespace sl::details;

TEST(JsonSceneFile, SelectsLastExtensionAndChecksInput) {
    EXPECT_FALSE(SceneFileFormat::forPath("scene"));
    EXPECT_FALSE(SceneFileFormat::forPath("x.scene.txt"));
    const auto format = SceneFileFormat::forPath("x.SCENE");
    ASSERT_TRUE(format);
    EXPECT_FALSE(format->decode("{"));
    EXPECT_FALSE(format->decode(Str{"{}\0bad", 6}));
    EXPECT_FALSE(format->decode(Str(100, '[') + Str(100, ']')));
    EXPECT_FALSE(format->decode(R"({"child":{"x":1,"x":2}})"));
    EXPECT_TRUE(format->decode(R"([{"x":1},{"x":2}])"));
}

TEST(JsonSceneFile, PreservesPrecisionAndOriginalOnFailure) {
    const kc::Path path{(std::filesystem::temp_directory_path() /
                         (kc::RandomEngine::get().uuid() + ".scene"))
                            .string()};
    const auto format = SceneFileFormat::forPath(path);
    ASSERT_TRUE(format);
    constexpr f64 number = 0.1234567890123456;
    ASSERT_TRUE(format->write(path, number, SceneWriteMode::createNew));
    EXPECT_FALSE(format->write(path, Str{"\xff"}, SceneWriteMode::replace));
    const auto read = format->read(path);
    ASSERT_TRUE(read);
    EXPECT_EQ(std::get<f64>(*read), number);
    ASSERT_TRUE(kc::FileSystem{}.remove(path));
    EXPECT_FALSE(
        format->write(path + "/missing.scene", number, SceneWriteMode::replace)
    );
}

}  // namespace
