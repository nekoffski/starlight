#include "SkyboxDrawBuilder.hh"

#include <algorithm>
#include <array>
#include <cmath>

namespace sl {
namespace {
constexpr auto viewBlockName = "skyboxView";
constexpr auto texturesBlockName = "skyboxTextures";

bool validUnprojection(const Mat4d& clipToSky) {
    // W is affine in clip coordinates. A shared sign at the corners keeps
    // both unprojected planes clear of a pole across the viewport.
    const bool positiveW = clipToSky[3].w > 0.0;
    for (const f64 depth : {0.0, 0.5}) {
        for (const f64 y : {-1.0, 1.0}) {
            for (const f64 x : {-1.0, 1.0}) {
                const auto point = clipToSky * Vec4d{x, y, depth, 1.0};
                if (not isFinite(point) || point.w == 0.0 ||
                    (point.w > 0.0) != positiveW) {
                    return false;
                }
            }
        }
    }
    return true;
}

Result<Mat4f> skyboxRays(const CameraMatrices& camera) {
    const auto& view = camera.worldToView;
    const Vec4f viewLastRow{view[0].w, view[1].w, view[2].w, view[3].w};
    if (not isFinite(view) || not isFinite(camera.viewToClip) ||
        viewLastRow != Vec4f{0.0f, 0.0f, 0.0f, 1.0f}) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid skybox camera matrices"
        );
    }

    const Mat4d viewToSky{glm::inverse(Mat3d{view})};
    const auto clipToSky = viewToSky * glm::inverse(Mat4d{camera.viewToClip});
    if (not validUnprojection(clipToSky)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid skybox camera projection"
        );
    }

    // Let P be the unprojected point at clip depth zero and D the depth
    // column. The direction is proportional to D.xyz * P.w - P.xyz * D.w.
    // This avoids subtracting two Cartesian points that may round together.
    const auto& depth = clipToSky[2];
    const auto rayColumn = [&](const Vec4d& point) {
        return Vec3d{depth} * point.w - Vec3d{point} * depth.w;
    };
    const auto horizontal = rayColumn(clipToSky[0]);
    const auto vertical = rayColumn(clipToSky[1]);
    const auto center = rayColumn(clipToSky[3]);
    if (not isFinite(horizontal) || not isFinite(vertical) ||
        not isFinite(center) || center == Vec3d{0.0}) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid skybox camera ray"
        );
    }

    const auto magnitude = [](const Vec3d& column) {
        return std::max(
            {std::abs(column.x), std::abs(column.y), std::abs(column.z)}
        );
    };
    const auto scale = std::max(
        {magnitude(horizontal), magnitude(vertical), magnitude(center)}
    );
    const Vec3f packedCenter{center / scale};
    if (packedCenter == Vec3f{0.0f}) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Skybox camera ray is out of range"
        );
    }

    // Bound the vertex calculation even at fullscreen triangle vertices
    // outside the viewport.
    return Mat4f{
        Vec4f{Vec3f{horizontal / scale}, 0.0f},
        Vec4f{Vec3f{vertical / scale}, 0.0f},
        Vec4f{0.0f},
        Vec4f{packedCenter, 0.0f},
    };
}

}  // namespace

Result<void> SkyboxDrawBuilder::validateGraphicsStages(
    ShaderInterfaceView shader
) {
    if (not shader.entryPoints.contains(ShaderStage::vertex) ||
        not shader.entryPoints.contains(ShaderStage::fragment)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Skybox requires a graphics shader"
        );
    }
    return {};
}

Result<void> SkyboxDrawBuilder::validateShader(
    const SkyboxBackground& skybox, const VertexLayout& layout,
    ShaderInterfaceView shader
) {
    if (const auto stages = SkyboxDrawBuilder::validateGraphicsStages(shader);
        not stages) {
        return stages;
    }
    if (not shader.vertexInputs) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Skybox shader does not declare vertex inputs"
        );
    }
    if (const auto vertices =
            validateVertexCompatibility(layout, *shader.vertexInputs);
        not vertices) {
        return vertices;
    }
    using Block = ShaderParameterValidator::BlockLayout;
    constexpr std::array blocks{
        Block{viewBlockName, sizeof(Mat4f)},
        Block{texturesBlockName, sizeof(Vec4u)}
    };
    if (const auto parameters = ShaderParameterValidator::validateBlockLayouts(
            shader.uniforms, blocks
        );
        not parameters) {
        return parameters;
    }
    if (const auto cube = shader.validateSampledResourceIndex(
            ShaderResourceKind::colorCube, skybox.texture.id
        );
        not cube) {
        return cube;
    }
    return shader.validateSampledResourceIndex(
        ShaderResourceKind::sampler, skybox.sampler.id
    );
}

Result<DrawGroup> SkyboxDrawBuilder::makeDraw(
    const SkyboxBackground& skybox, const CameraMatrices& camera,
    const ShaderDescription& shader
) {
    if (const auto stages =
            SkyboxDrawBuilder::validateGraphicsStages(shader.interface());
        not stages) {
        return Error::unexpected(stages.error());
    }
    const auto rays = skyboxRays(camera);
    if (not rays) {
        return Error::unexpected(rays.error());
    }
    const Vec4u indices{skybox.texture.id, skybox.sampler.id, 0, 0};
    return DrawGroup{
        .primitives = {{.primitive = skybox.fullscreenTriangle}},
        .shader = skybox.shader,
        .parameters =
            {ShaderParameterBlock::fromValue(viewBlockName, *rays),
             ShaderParameterBlock::fromValue(texturesBlockName, indices)},
        .sampledResources =
            {.textures = {skybox.texture}, .samplers = {skybox.sampler}},
        .textureRequirements = {
            {skybox.texture, ShaderResourceKind::colorCube}
        },
    };
}

}  // namespace sl
