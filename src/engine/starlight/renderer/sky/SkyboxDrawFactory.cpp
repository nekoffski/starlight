#include "SkyboxDrawFactory.hh"

#include <algorithm>
#include <cmath>

namespace sl {
namespace {

bool validUnprojection(const glm::dmat4& clipToSky) {
    // W is affine in clip coordinates. A shared sign at the corners keeps
    // both unprojected planes clear of a pole across the viewport.
    const bool positiveW = clipToSky[3].w > 0.0;
    for (const f64 depth : {0.0, 0.5}) {
        for (const f64 y : {-1.0, 1.0}) {
            for (const f64 x : {-1.0, 1.0}) {
                const auto point = clipToSky * glm::dvec4{x, y, depth, 1.0};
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

    const glm::dmat4 viewToSky{glm::inverse(glm::dmat3{view})};
    const auto clipToSky =
        viewToSky * glm::inverse(glm::dmat4{camera.viewToClip});
    if (not validUnprojection(clipToSky)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid skybox camera projection"
        );
    }

    // Let P be the unprojected point at clip depth zero and D the depth
    // column. The direction is proportional to D.xyz * P.w - P.xyz * D.w.
    // This avoids subtracting two Cartesian points that may round together.
    const auto& depth = clipToSky[2];
    const auto rayColumn = [&](const glm::dvec4& point) {
        return glm::dvec3{depth} * point.w - glm::dvec3{point} * depth.w;
    };
    const auto horizontal = rayColumn(clipToSky[0]);
    const auto vertical = rayColumn(clipToSky[1]);
    const auto center = rayColumn(clipToSky[3]);
    if (not isFinite(horizontal) || not isFinite(vertical) ||
        not isFinite(center) || center == glm::dvec3{0.0}) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid skybox camera ray"
        );
    }

    const auto magnitude = [](const glm::dvec3& column) {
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

Result<RenderItem> SkyboxDrawFactory::forView(
    const SkyboxBackground& skybox, const CameraMatrices& camera,
    const ShaderDescription& shader
) {
    if (not shader.entryPoints.contains(ShaderStage::vertex) ||
        not shader.entryPoints.contains(ShaderStage::fragment)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Skybox requires a graphics shader"
        );
    }
    const auto rays = skyboxRays(camera);
    if (not rays) {
        return Error::unexpected(rays.error());
    }
    const Vec4u indices{skybox.texture.id, skybox.sampler.id, 0, 0};
    return RenderItem{
        .primitives = {{.primitive = skybox.fullscreenTriangle}},
        .shader = skybox.shader,
        .parameters =
            {ShaderParameterBlock::fromValue("skyboxView", *rays),
             ShaderParameterBlock::fromValue("skyboxTextures", indices)},
        .sampledResources =
            {.textures = {skybox.texture}, .samplers = {skybox.sampler}},
        .textureRequirements = {
            {skybox.texture, ShaderResourceKind::colorCube}
        },
    };
}

}  // namespace sl
