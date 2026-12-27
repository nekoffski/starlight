#pragma once

#include <QTemporaryDir>
#include <kcore/io/FileSystem.hh>

#include "EditorRenderResources.hh"
#include "ShaderFixture.hh"
#include "TestAssetRenderer.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/core/Config.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"

namespace sl::editor::test {

class RenderSettingsFixture {
    kc::Path assetDirectory() const {
        return kc::Path{m_directory.path().toStdString()};
    }

    QTemporaryDir m_directory;

   public:
    enum class BloomShaderFiles { complete, missingBlur };
    enum class GizmoShaderFile { present, missing };

    Result<EditorRenderResources> makeResources(
        BloomShaderFiles bloom = BloomShaderFiles::complete,
        GizmoShaderFile gizmo = GizmoShaderFile::present
    ) {
        if (not m_directory.isValid()) {
            return Error::unexpected(
                kc::ErrorCode::fileSystemError,
                "Could not create render settings fixture directory"
            );
        }
        const auto root = assetDirectory();

        for (const Str path :
             {testModelShader, "shaders/postprocess/tone_mapping.metallib",
              "shaders/shadow_caster.metallib",
              "shaders/metallic_roughness_shadowed.metallib",
              "shaders/postprocess/bloom_extract.metallib",
              "shaders/transform_gizmo.metallib",
              "shaders/bounding_box.metallib"}) {
            if (gizmo == GizmoShaderFile::missing &&
                path == "shaders/transform_gizmo.metallib") {
                continue;
            }
            if (const auto written =
                    ShaderFixture::write(kc::Path::join(root, path));
                not written) {
                return Error::unexpected(written.error());
            }
        }
        if (bloom == BloomShaderFiles::complete) {
            if (const auto written = ShaderFixture::write(
                    kc::Path::join(
                        root, "shaders/postprocess/bloom_blur.metallib"
                    )
                );
                not written) {
                return Error::unexpected(written.error());
            }
        }

        return EditorRenderResources::create(
            assets, testModelShader, ForwardPointShadowSettings{}.nearPlane
        );
    }

    TestAssetRenderer renderer;
    AssetSystem assets{
        Config{.paths = {.assets = assetDirectory()}}, renderer.proxy()
    };
};

}  // namespace sl::editor::test
