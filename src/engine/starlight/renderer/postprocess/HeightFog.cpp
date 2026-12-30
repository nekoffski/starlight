#include "HeightFog.hh"

#include <cmath>
#include <kcore/Functional.hh>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include "starlight/math/Math.hh"
#include "starlight/renderer/core/Depth.hh"
#include "starlight/renderer/core/ShaderDataLayout.hh"
#include "starlight/renderer/core/Texture.hh"
#include "starlight/renderer/frame/graph/FramePass.hh"

namespace sl {
namespace {

// Matches HeightFogParameters in height_fog.slang.
struct HeightFogParameters {
    Mat4f clipToRay;
    Vec4f colorAndDensity;
    Vec4f layer;
    Vec4f inverseDepth;
};

bool isSupportedCamera(const CameraMatrices& camera) {
    const auto& view = camera.worldToView;
    const auto& projection = camera.viewToClip;
    if (not isFinite(view) || not isFinite(projection)) {
        return false;
    }

    const Vec4f viewLastRow{view[0].w, view[1].w, view[2].w, view[3].w};
    if (viewLastRow != Vec4f{0, 0, 0, 1}) {
        return false;
    }

    // Reciprocal eye depth must be constant across each clip plane.
    const bool parallelDepthPlanes =
        projection[0].z == 0 && projection[1].z == 0;

    // Forward, zero-to-one perspective with clip W equal to -view Z.
    const Vec4f clipW{
        projection[0].w, projection[1].w, projection[2].w, projection[3].w
    };
    const bool perspective = clipW == Vec4f{0, 0, -1, 0} &&
                             projection[3].x == 0 && projection[3].y == 0 &&
                             projection[2].z < -1 && projection[3].z < 0;

    return parallelDepthPlanes && perspective &&
           glm::determinant(Mat3d{view}) != 0 &&
           glm::determinant(Mat4d{projection}) != 0;
}

Result<HeightFogParameters> makeParameters(
    const CameraMatrices& camera, const HeightFogSettings& settings
) {
    if (not isSupportedCamera(camera)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid height fog camera"
        );
    }

    // Drop translation before unprojecting. A ray at unit eye depth stays
    // precise even when the camera is far from the world origin.
    const auto viewToWorld = glm::inverse(Mat4d{camera.worldToView});
    const Mat4d rayToWorld{Mat3d{viewToWorld}};
    const auto clipToRay = rayToWorld * glm::inverse(Mat4d{camera.viewToClip});

    constexpr f64 maxFloat = std::numeric_limits<f32>::max();

    // The shader interpolates reciprocal depth. Both endpoints must remain
    // distinct after conversion to single precision.
    const f64 inverseNear = clipToRay[3].w;
    const f64 inverseFar = inverseNear + clipToRay[2].w;
    const bool validDepth =
        inverseNear <= maxFloat &&
        inverseFar >= std::numeric_limits<f32>::min() &&
        static_cast<f32>(inverseNear) > static_cast<f32>(inverseFar);

    const f64 eyeHeight = viewToWorld[3].y - settings.baseHeight;
    const f64 maximumHeight = std::abs(eyeHeight) + settings.maxDistance;
    const bool validHeight = maximumHeight <= maxFloat &&
                             maximumHeight * settings.heightFalloff <= maxFloat;

    // Keep squared ray lengths and reconstructed distances representable.
    const auto rayBound = glm::abs(Vec3d{clipToRay[0]}) +
                          glm::abs(Vec3d{clipToRay[1]}) +
                          glm::abs(Vec3d{clipToRay[3]});
    const bool validRays = glm::dot(rayBound, rayBound) <= maxFloat &&
                           glm::length(rayBound) <= maxFloat * inverseFar;

    if (not validDepth || not validHeight || not validRays) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Height fog camera is out of range"
        );
    }

    return HeightFogParameters{
        .clipToRay = Mat4f{clipToRay},
        .colorAndDensity = Vec4f{settings.color, settings.density},
        .layer =
            Vec4f{eyeHeight, settings.heightFalloff, settings.maxDistance, 0},
        .inverseDepth = Vec4f{inverseNear, inverseFar, 0, 0},
    };
}

Result<ColorTextureDescription> describeOutput(
    const FramePlan& frame, const HeightFog::Inputs& inputs
) {
    if (inputs.color.value >= frame.colorTextures.size() ||
        inputs.depth.value >= frame.depthTextures.size()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Undeclared height fog input"
        );
    }

    const auto& color = frame.colorTextures[inputs.color.value];
    const auto& depth = frame.depthTextures[inputs.depth.value];
    if (const auto r = color.validate(); not r) {
        return Error::unexpected(r.error());
    }
    const bool matchingExtent =
        depth.width == color.width && depth.height == color.height;
    const bool validFormats = depth.shape == TextureShape::texture2D &&
                              color.format == TextureFormat::rgba16float;
    if (not matchingExtent || not validFormats) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Height fog requires matching HDR color and depth"
        );
    }

    return color;
}

}  // namespace

Result<void> HeightFogSettings::validate() const {
    constexpr f32 maxHalf = 65504.0f;
    const bool validColor = isFinite(color) &&
                            glm::all(glm::greaterThanEqual(color, Vec3f{0})) &&
                            glm::all(glm::lessThanEqual(color, Vec3f{maxHalf}));

    const bool validDensity = std::isfinite(density) && density >= 0;
    const bool validFalloff =
        std::isfinite(heightFalloff) && heightFalloff >= 0;
    const bool validDistance = std::isfinite(maxDistance) && maxDistance > 0;
    const bool validLayer = std::isfinite(baseHeight) && validDensity &&
                            validFalloff && validDistance &&
                            std::isfinite(density * maxDistance) &&
                            std::isfinite(heightFalloff * maxDistance);

    if (not shader.valid() || not validColor || not validLayer) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid height fog settings"
        );
    }
    return {};
}

Result<FrameColorId> HeightFog::append(
    FramePlan& frame, const Inputs& inputs, const HeightFogSettings& settings
) {
    if (const auto r = settings.validate(); not r) {
        return Error::unexpected(r.error());
    }

    const auto outputTexture = describeOutput(frame, inputs);
    if (not outputTexture) {
        return Error::unexpected(outputTexture.error());
    }

    const auto parameters = makeParameters(inputs.camera, settings);
    if (not parameters) {
        return Error::unexpected(parameters.error());
    }

    std::vector<DrawGroup> draws;
    draws.push_back({
        .primitives = {{.primitive = inputs.fullscreenTriangle}},
        .shader = settings.shader,
        .parameters = {
            ShaderParameterBlock::fromValue("heightFog", *parameters)
        },
    });

    const FrameColorId output{frame.colorTextures.size()};
    FramePassDescription description{
        .label = "Height fog",
        .colorAttachments = {{.target = output, .loadOp = LoadOp::clear}},
        .frameDepthReads = {{inputs.depth, "sceneDepthIndex"}},
        .frameColorReads = {{inputs.color, "sceneColorIndex"}},
    };
    PassPlan pass{
        .description = std::move(description),
        .drawLists = {
            {.draws = std::make_shared<const DrawGroupList>(std::move(draws))}
        },
    };

    frame.colorTextures.push_back(*outputTexture);
    KCORE_NAMED_DEFER(rollback) { frame.colorTextures.pop_back(); };
    frame.passes.push_back(std::move(pass));
    rollback.dismiss();
    return output;
}

}  // namespace sl
