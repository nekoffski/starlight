#pragma once

#include <kcore/Concepts.hh>
#include <kcore/io/FileSystem.hh>

#include "SkyboxShaderFixture.hh"
#include "starlight/core/Error.hh"

namespace sl::editor::test {

inline constexpr auto testModelShader = "shaders/metallic_roughness.metallib";

class ShaderFixture final : public kc::StaticClass {
   public:
    static Result<void> write(const kc::Path& path) {
        const kc::FileSystem files;
        if (const auto result = files.createDirectory(path.parent());
            not result) {
            return result;
        }
        if (const auto result = files.writeFile(path, "A"); not result) {
            return result;
        }
        return files.writeFile(
            path + ".json",
            R"({"entryPoints":[{"stage":"vertex","name":"vertexMain","parameters":[]}]})"
        );
    }
    static Result<void> writeSkybox(const kc::Path& path) {
        if (auto result = write(path); not result) {
            return result;
        }
        return kc::FileSystem{}.writeFile(
            path + ".json", sl::test::skyboxShaderReflection
        );
    }
};

}  // namespace sl::editor::test
