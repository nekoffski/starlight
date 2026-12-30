#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/packing.hpp>
#include <kcore/io/FileSystem.hh>
#include <string_view>
#include <vector>

#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/geometry/Vertex.hh"
#include "starlight/platform/metal/MetalRenderPass.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frame/DrawParameters.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/renderer/lighting/ForwardLightingParameters.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"

namespace {
using namespace sl;

Result<DeviceBufferHandle> uploadTestSurface(MetalResourcePool& resources) {
    const Vec3f normal{0, 0, 1};
    const std::array vertices{
        Vertex3{{-4, -4, 0}, normal, {}, {1, 0, 0, 1}},
        Vertex3{{8, -4, 0}, normal, {}, {1, 0, 0, 1}},
        Vertex3{{-4, 8, 0}, normal, {}, {1, 0, 0, 1}},
    };
    Bytes bytes(sizeof(vertices));
    std::memcpy(bytes.data(), vertices.data(), bytes.size());
    return resources.createBuffer(
        {.usage = DeviceBufferUsage::vertexBuffer, .bytes = std::move(bytes)}
    );
}

struct LightingCase {
    std::string_view label;
    MetallicRoughnessParameters surface;
    const CameraMatrices& camera;
    std::array<int, 3> rgb;
    f32 intensity{0.5f};
    Vec3f directionTo{0, 0, 1};
    u32 column{1};
    std::vector<PointLight> pointLights;
    DiffuseIrradiance diffuseIrradiance;
    Opt<SpecularEnvironment> reflections;
    SurfaceMapParameters maps{};
    TransformParameters transform{};
    Vec3f sunlight{1.0f};
    std::vector<RectLight> rectLights;
};

void checkRectLights(
    const auto& check, const CameraMatrices& ortho,
    const CameraMatrices& rotatedOrtho
) {
    constexpr RectLight panel{
        .center = {0, 0, 1},
        .halfWidth = {-0.5f, 0, 0},
        .range = 10,
    };

    // Midpoint integration over the unit square of z² / (pi * distance⁴)
    // gives 0.23946 at one meter and 0.07348 at two. At unit roughness
    // both lobes use that coverage with weights 0.96 * base and 0.015696.
    LightingCase diffuse{
        .label = "square panel at one meter",
        .surface = {1, 0},
        .camera = ortho,
        .rgb = {42, 19, 10},
        .intensity = 0,
        .rectLights = {panel},
    };
    check(diffuse);

    auto& emitter = diffuse.rectLights.front();
    diffuse.label = "warm panel";
    emitter.radiance = {2, 1, 0};
    diffuse.rgb = {84, 19, 0};
    check(diffuse);

    diffuse.label = "farther panel covers less of the hemisphere";
    emitter = panel;
    emitter.center.z = 2;
    diffuse.rgb = {13, 6, 3};
    check(diffuse);

    diffuse.label = "range ends at the nearest edge";
    emitter.range = 2;
    diffuse.rgb = {0, 0, 0};
    check(diffuse);

    diffuse.label = "back of panel";
    emitter = panel;
    emitter.halfWidth.x *= -1;
    diffuse.rgb = {0, 0, 0};
    check(diffuse);

    diffuse.label = "disabled panel";
    emitter = panel;
    emitter.radiance = Vec3f{0.0f};
    diffuse.rgb = {0, 0, 0};
    check(diffuse);

    diffuse.label = "nearly touching panel covers the hemisphere";
    emitter = panel;
    emitter.center.z = 0.001f;
    diffuse.rgb = {175, 77, 41};
    check(diffuse);

    diffuse.label = "vertical panel straddling receiver horizon";
    emitter.center = {0.5f, 0, 0};
    emitter.halfWidth = {0, 0, 0.5f};
    diffuse.rgb = {20, 9, 5};
    check(diffuse);

    diffuse.label = "panel entirely below receiver horizon";
    emitter.center.z = -1;
    diffuse.rgb = {0, 0, 0};
    check(diffuse);

    LightingCase glossy{
        .label = "polished metal reflects the panel at center",
        .surface = {0.2f, 1},
        .camera = ortho,
        .rgb = {156, 67, 34},
        .intensity = 0,
        .rectLights = {RectLight{
            .center = {0, 0, 1},
            .halfWidth = {-0.25f, 0, 0},
            .halfHeight = {0, 0.25f, 0},
            .range = 10,
        }},
    };
    check(glossy);

    const LightingCase oblique{
        .label = "view rotation moves the reflection off center",
        .surface = glossy.surface,
        .camera = rotatedOrtho,
        .rgb = {0, 0, 0},
        .intensity = 0,
        .rectLights = glossy.rectLights,
    };
    check(oblique);

    glossy.label = "narrow panel misses the flank";
    glossy.column = 2;
    glossy.rgb = {0, 0, 0};
    check(glossy);

    glossy.label = "wider panel reaches the flank";
    glossy.rectLights.front().halfWidth.x = -0.85f;
    glossy.rgb = {156, 67, 34};
    check(glossy);

    glossy.label = "roughness softens the flank";
    glossy.surface.perceptualRoughness = 0.7f;
    glossy.rgb = {35, 15, 8};
    check(glossy);
}

TEST(MetallicRoughness, RendersDirectLightForOpaqueMaterials) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto available = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not available || not available->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    if (not kc::FileSystem{}.isFile(STARLIGHT_METALLIC_ROUGHNESS_SHADER)) {
        GTEST_SKIP() << "Compile the stock metallic–roughness shader";
    }

    MetalContext context;
    MetalResourcePool resources{{}, context};
    const auto shader = ShaderLoader::loadShaderDescription(
        STARLIGHT_METALLIC_ROUGHNESS_SHADER
    );
    ASSERT_TRUE(shader) << shader.error().message();
    const auto surface = std::ranges::find(
        shader->uniforms, MetallicRoughnessParameters::blockName,
        &ShaderUniform::name
    );
    ASSERT_NE(surface, shader->uniforms.end());
    EXPECT_EQ(surface->size, sizeof(MetallicRoughnessParameters));
    const auto view =
        std::ranges::find(shader->uniforms, "view", &ShaderUniform::name);
    ASSERT_NE(view, shader->uniforms.end());
    EXPECT_EQ(view->size, sizeof(CameraMatrices));
    const auto point = std::ranges::find(
        shader->uniforms, ForwardPointLightParameters::blockName,
        &ShaderUniform::name
    );
    ASSERT_NE(point, shader->uniforms.end());
    EXPECT_EQ(point->size, sizeof(ForwardPointLightParameters));
    const auto rect = std::ranges::find(
        shader->uniforms, ForwardRectLightParameters::blockName,
        &ShaderUniform::name
    );
    ASSERT_NE(rect, shader->uniforms.end());
    EXPECT_EQ(rect->size, sizeof(ForwardRectLightParameters));

    const auto handle = resources.createShader(*shader);
    ASSERT_TRUE(handle) << handle.error().message();
    const auto pipeline = resources.createGraphicsPipeline({
        .attachmentFormats = {.color = TextureFormat::bgra8unorm},
        .shader = *handle,
        .vertexLayout = Vertex3::layout(),
    });
    ASSERT_TRUE(pipeline) << pipeline.error().message();
    const auto vertices = uploadTestSurface(resources);
    const auto white = resources.createTexture(
        {.width = 1, .height = 1, .pixels = {255, 255, 255, 128}}
    );
    const auto packed = resources.createTexture(
        {.width = 1, .height = 1, .pixels = {42, 166, 0, 255}}
    );
    const auto tilted = resources.createTexture(
        {.width = 1, .height = 1, .pixels = {128, 255, 128, 255}}
    );
    const auto glow = resources.createTexture(
        {.width = 1,
         .height = 1,
         .format = TextureFormat::rgba8unormSrgb,
         .pixels = {128, 255, 0, 255}}
    );
    ASSERT_TRUE(packed);
    ASSERT_TRUE(tilted);
    ASSERT_TRUE(glow);
    const auto sampler = resources.createSampler({});
    ASSERT_TRUE(vertices);
    ASSERT_TRUE(white);
    ASSERT_TRUE(sampler);

    constexpr u32 width = 3;
    auto* description = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatBGRA8Unorm, width, 1, false
    );
    description->setUsage(MTL::TextureUsageRenderTarget);
    description->setStorageMode(MTL::StorageModeShared);
    auto target = NS::TransferPtr(context.device().newTexture(description));
    ASSERT_TRUE(target);
    auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color = pass->colorAttachments()->object(0);
    color->setTexture(target.get());
    color->setLoadAction(MTL::LoadActionClear);
    color->setStoreAction(MTL::StoreActionStore);

    const Mat4f identity{1.0f};
    const auto straight = glm::translate(identity, Vec3f{0, 0, -2});
    const auto turned = [&](f32 radians) {
        return straight * glm::rotate(identity, radians, Vec3f{0, 1, 0});
    };
    const CameraMatrices ortho{
        .worldToView = straight,
        .viewToClip = glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 20.0f),
    };
    const CameraMatrices perspective{
        .worldToView = glm::translate(identity, Vec3f{-0.5f, 0, -2}),
        .viewToClip =
            glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, 0.1f, 20.0f),
    };
    const CameraMatrices rotatedOrtho{
        .worldToView = turned(glm::radians(30.0f)),
        .viewToClip = ortho.viewToClip
    };
    const CameraMatrices grazingOrtho{
        .worldToView = turned(std::acos(0.01f)), .viewToClip = ortho.viewToClip
    };
    const CameraMatrices reverseOrtho{
        .worldToView = turned(glm::radians(180.0f)),
        .viewToClip = ortho.viewToClip
    };
    const Vec3f headOn{0, 0, 1};
    // Expected linear RGB bytes for base color (0.7, 0.3, 0.15).
    const std::array cases{
        LightingCase{"dielectric", {0.65f, 0.0f}, ortho, {30, 14, 8}},
        LightingCase{"half metal", {0.65f, 0.5f}, ortho, {35, 16, 8}},
        LightingCase{"metal", {0.65f, 1.0f}, ortho, {40, 17, 9}},
        LightingCase{
            "tight highlight", {0.35f, 1.0f}, ortho, {142, 61, 30}, 0.15f
        },
        LightingCase{
            "broad highlight", {0.65f, 1.0f}, ortho, {12, 5, 3}, 0.15f
        },
        LightingCase{
            "tight falloff",
            {0.35f, 1.0f},
            perspective,
            {13, 6, 3},
            0.5f,
            headOn,
            2
        },
        LightingCase{
            "broad falloff",
            {0.65f, 1.0f},
            perspective,
            {24, 10, 5},
            0.5f,
            headOn,
            2
        },
        LightingCase{
            "rotated parallel rays",
            {0.35f, 1.0f},
            rotatedOrtho,
            {19, 8, 4},
            0.5f,
            headOn,
            2
        },
        LightingCase{
            "roughness floor", {0.0f, 1.0f}, ortho, {35, 15, 7}, 1e-5f
        },
        LightingCase{
            "grazing mirror",
            {0.0f, 1.0f},
            grazingOrtho,
            {96, 94, 93},
            2e-7f,
            {std::sqrt(0.9999f), 0, 0.01f}
        },
        LightingCase{"no light", {0.65f, 0.0f}, ortho, {0, 0, 0}, 0.0f},
        LightingCase{
            "emission without lights",
            {.emissiveRadiance = {0.5f, 0.25f, 0.125f}},
            ortho,
            {128, 64, 32},
            0.0f
        },
        LightingCase{
            "light behind surface",
            {0.65f, 0.0f},
            ortho,
            {0, 0, 0},
            0.5f,
            -headOn
        },
        LightingCase{
            "view behind surface", {0.65f, 0.0f}, reverseOrtho, {0, 0, 0}
        },
    };
    DiffuseIrradiance environment;
    environment.coefficients[2] = Vec3f{1};
    const std::array environmentCases{
        LightingCase{
            .label = "world +Z diffuse environment",
            .surface = {0.65f, 0.0f},
            .camera = ortho,
            .rgb = {28, 12, 6},
            .intensity = 0.0f,
            .diffuseIrradiance = environment
        },
        LightingCase{
            .label = "rotated view keeps world-space irradiance",
            .surface = {0.65f, 0.0f},
            .camera = rotatedOrtho,
            .rgb = {28, 12, 6},
            .intensity = 0.0f,
            .diffuseIrradiance = environment
        },
        LightingCase{
            .label = "metal has zero diffuse response",
            .surface = {0.65f, 1.0f},
            .camera = ortho,
            .rgb = {0, 0, 0},
            .intensity = 0.0f,
            .diffuseIrradiance = environment
        },
    };
    const auto pointAt = [&](std::string_view label, f32 distance,
                             std::array<int, 3> rgb, f32 intensity = 1.0f) {
        return LightingCase{
            .label = label,
            .surface = {0.65f, 1.0f},
            .camera = ortho,
            .rgb = rgb,
            .intensity = 0.0f,
            .pointLights = {
                {.position = {0, 0, distance},
                 .color = {0.5f, 0.25f, 1.0f},
                 .intensity = intensity,
                 .range = 4.0f}
            },
        };
    };
    auto emissivePoint =
        pointAt("point light adds to emission", 1.0f, {71, 72, 145});
    emissivePoint.surface.emissiveRadiance = {0.125f, 0.25f, 0.5f};
    const std::array pointCases{
        pointAt("point tint at one unit", 1.0f, {39, 8, 17}),
        pointAt("point falloff at two units", 2.0f, {9, 2, 4}),
        pointAt("point at range", 4.0f, {0, 0, 0}),
        pointAt("point beyond range", 5.0f, {0, 0, 0}),
        pointAt("coincident point", 0.0f, {0, 0, 0}),
        pointAt("point inside near floor", 0.005f, {4, 1, 2}, 1e-5f),
        emissivePoint,
    };
    // A bright +Z face at level zero and a quarter-strength uniform last
    // level isolate orientation and interpolation from the CPU bake.
    constexpr u32 edge = 2;
    constexpr u32 facePixels = edge * edge;
    std::array<u64, cubeFaceCount*(facePixels + 1)> pixelsByLevel{};
    std::fill_n(
        pixelsByLevel.begin() + u32(CubeFace::positiveZ) * facePixels,
        facePixels, glm::packHalf4x16(Vec4f{1.0f})
    );
    std::fill_n(
        pixelsByLevel.begin() + cubeFaceCount * facePixels, cubeFaceCount,
        glm::packHalf4x16(Vec4f{0.25f})
    );
    TextureUploadData upload{
        .width = edge,
        .height = edge,
        .format = TextureFormat::rgba16float,
        .pixels = Bytes(sizeof(pixelsByLevel)),
        .shape = TextureShape::cube,
        .mipLevels = 2,
    };
    std::memcpy(
        upload.pixels.data(), pixelsByLevel.data(), sizeof(pixelsByLevel)
    );
    const auto cube = resources.createTexture(upload);
    const auto linear = resources.createSampler(
        {.filter = TextureFilter::linear,
         .addressMode = TextureAddressMode::clampToEdge}
    );
    ASSERT_TRUE(cube);
    ASSERT_TRUE(linear);
    const SpecularEnvironment sky{.texture = *cube, .sampler = *linear};
    const CameraMatrices sideView{
        .worldToView = turned(glm::radians(70.0f)),
        .viewToClip = ortho.viewToClip
    };
    const std::array reflectionCases{
        LightingCase{
            .label = "mirror toward +Z",
            .surface = {0, 1},
            .camera = ortho,
            .rgb = {179, 78, 40},
            .intensity = 0,
            .reflections = sky
        },
        LightingCase{
            .label = "weak dielectric",
            .surface = {0, 0},
            .camera = ortho,
            .rgb = {12, 12, 12},
            .intensity = 0,
            .reflections = sky
        },
        // A 30-degree turn in world space still samples +Z, near its
        // linear filtering border. A view-space ray would already hit X.
        LightingCase{
            .label = "mirror near edge of +Z",
            .surface = {0, 1},
            .camera = rotatedOrtho,
            .rgb = {165, 72, 37},
            .intensity = 0,
            .reflections = sky
        },
        LightingCase{
            .label = "mirror rotates off +Z",
            .surface = {0, 1},
            .camera = sideView,
            .rgb = {0, 0, 0},
            .intensity = 0,
            .reflections = sky
        },
        LightingCase{
            .label = "fractional roughness",
            .surface = {0.5f, 1},
            .camera = ortho,
            .rgb = {81, 35, 18},
            .intensity = 0,
            .reflections = sky
        },
        LightingCase{
            .label = "rough peak",
            .surface = {1, 1},
            .camera = ortho,
            .rgb = {20, 8, 4},
            .intensity = 0,
            .reflections = sky
        },
        LightingCase{
            .label = "rough off-axis",
            .surface = {1, 1},
            .camera = sideView,
            .rgb = {20, 8, 4},
            .intensity = 0,
            .reflections = sky
        },
    };

    const ShaderResourceDependencies sampledResources{
        .textures = {*white, *packed, *tilted, *glow}, .samplers = {*sampler}
    };
    const auto check = [&](const LightingCase& sample,
                           Config::Renderer config = {},
                           bool fillLists = false) {
        SCOPED_TRACE(sample.label);
        RenderRequest request{
            .scene =
                {.pointLights = sample.pointLights,
                 .diffuseIrradiance = sample.diffuseIrradiance,
                 .specularEnvironment = sample.reflections,
                 .rectLights = sample.rectLights},
            .views = {{.camera = sample.camera}},
        };
        if (sample.intensity > 0.0f) {
            request.scene.directionalLights.push_back(
                std::make_shared<const DirectionalLight>(DirectionalLight{
                    .directionTo = sample.directionTo,
                    .intensity = sample.intensity,
                    .color = sample.sunlight,
                })
            );
        }
        if (fillLists) {
            // Split each reference light across the first and last entries.
            // Skipping either end changes the expected linear pixel value.
            request.scene.directionalLights.resize(
                config.maxDirectionalLights,
                std::make_shared<const DirectionalLight>(
                    DirectionalLight{.intensity = 0}
                )
            );
            request.scene.directionalLights.back() =
                request.scene.directionalLights.front();
            request.scene.pointLights.resize(
                config.maxPointLights, PointLight{.intensity = 0}
            );
            request.scene.pointLights.back() =
                request.scene.pointLights.front();
        }
        const auto frame = ForwardRenderPath{}.prepare(
            std::move(request), {.limits = ForwardLightLimits{config}}
        );
        ASSERT_TRUE(frame) << frame.error().message();
        const DrawGroup item{
            .parameters = {
                ShaderParameterBlock::fromValue("transform", sample.transform),
                ShaderParameterBlock::fromValue(
                    "draw", Vec4u{white->id, sampler->id, 0, 0}
                ),
                ShaderParameterBlock::fromValue(
                    "baseColor", Vec4f{0.7f, 0.3f, 0.15f, 0.2f}
                ),
                ShaderParameterBlock::fromValue("surfaceMaps", sample.maps),
                ShaderParameterBlock::fromValue(
                    "normalMap", Vec4u{tilted->id, sampler->id, 0, 0}
                ),
                ShaderParameterBlock::fromValue(
                    "metallicRoughnessMap", Vec4u{packed->id, sampler->id, 0, 0}
                ),
                ShaderParameterBlock::fromValue(
                    "emissiveMap", Vec4u{glow->id, sampler->id, 0, 0}
                ),
                ShaderParameterBlock::fromValue(
                    Str{MetallicRoughnessParameters::blockName}, sample.surface
                ),
            },
        };
        const auto blocks = DrawParameters::select(
            *shader, item, frame->passes.front().parameters
        );

        auto dependencies = sampledResources;
        dependencies.mergeWith(frame->resources);
        auto* commands = context.commandQueue().commandBuffer();
        auto* native = commands->renderCommandEncoder(pass);
        ASSERT_NE(native, nullptr);
        {
            MetalRenderPassEncoder encoder{resources, native, *pass};
            ASSERT_TRUE(encoder.setPipeline(*pipeline));
            ASSERT_TRUE(encoder.setVertexBuffer({.handle = *vertices}));
            const auto r = encoder.setShaderParameters(blocks, dependencies);
            ASSERT_TRUE(r) << r.error().message();
            ASSERT_TRUE(encoder.draw(3));
        }
        commands->commit();
        commands->waitUntilCompleted();
        ASSERT_EQ(commands->status(), MTL::CommandBufferStatusCompleted);

        std::array<Byte, width * rgba8BytesPerPixel> pixels;
        target->getBytes(
            pixels.data(), pixels.size(), MTL::Region(0, 0, width, 1), 0
        );
        const auto start = sample.column * rgba8BytesPerPixel;
        for (u32 channel = 0; channel < 3; ++channel) {
            EXPECT_NEAR(pixels[start + 2 - channel], sample.rgb[channel], 1);
        }
        EXPECT_EQ(pixels[start + 3], 255);
    };

    auto skyMapped = reflectionCases[1];
    skyMapped.label = "packed blue suppresses sky metal reflectance";
    skyMapped.surface.metallic = 1;
    skyMapped.maps.hasMetallicRoughness = 1;
    check(skyMapped);

    auto mapped = cases.front();
    mapped.label = "linear roughness G and metallic B modulate the factors";
    mapped.surface.perceptualRoughness = 1.0f;
    mapped.surface.metallic = 1.0f;
    mapped.maps.hasMetallicRoughness = 1;
    check(mapped);

    mapped.label = "zero normal scale preserves direct lighting";
    mapped.maps.hasNormal = 1;
    mapped.maps.normalScale = 0;
    check(mapped);

    mapped.label = "tangent normal turns away from head-on lighting";
    mapped.maps.normalScale = 1;
    mapped.rgb = {0, 0, 0};
    check(mapped);

    mapped.label = "a negative model scale flips the bitangent sign";
    mapped.transform.modelToWorld[0][0] = -1;
    mapped.transform.normalToWorld[0][0] = -1;
    mapped.directionTo = {0, -1, 0};
    check(mapped);

    mapped.intensity = 0;
    mapped.maps.hasEmissive = 1;
    mapped.label = "zero emissive factor keeps the mask dark";
    check(mapped);

    mapped.label = "emissive sRGB times linear radiance";
    mapped.surface.emissiveRadiance = {1, 0.5f, 1};
    mapped.rgb = {55, 128, 0};
    check(mapped);

    for (const auto& sample : cases) {
        check(sample);
    }
    for (const auto& sample : environmentCases) {
        check(sample);
    }
    for (const auto& sample : reflectionCases) {
        check(sample);
    }
    for (const auto& sample : pointCases) {
        check(sample);
    }

    checkRectLights(check, ortho, rotatedOrtho);

    LightingCase daylight{
        "double daylight", {0.65f, 1.0f}, ortho, {80, 34, 17}, 1.0f
    };
    check(daylight);

    daylight.label = "dusk tint";
    daylight.sunlight = {1.0f, 0.5f, 0.25f};
    daylight.rgb = {80, 17, 4};
    check(daylight);

    auto beam = pointAt("on axis", 1.0f, {39, 8, 17});
    auto& lamp = beam.pointLights.front();
    lamp.cone = SpotCone{
        .directionFrom = {0, 0, -2},
        .innerAngleDegrees = 10,
        .outerAngleDegrees = 35,
    };
    check(beam);

    // Axis dot product 0.9 lies near the midpoint of the cosine ramp.
    beam.label = "penumbra";
    lamp.cone->directionFrom = {std::sqrt(0.19f), 0, -0.9f};
    beam.rgb = {19, 4, 8};
    check(beam);

    beam.label = "outside beam";
    lamp.cone->directionFrom = {1, 0, -1};
    beam.rgb = {0, 0, 0};
    check(beam);

    beam.label = "behind source";
    lamp.cone->directionFrom = {0, 0, 1};
    check(beam);

    beam.label = "disabled source";
    lamp.cone->directionFrom = {0, 0, -1};
    lamp.intensity = 0;
    check(beam);

    beam.label = "coincident spotlight";
    lamp.position = Vec3f{0.0f};
    lamp.intensity = 1;
    check(beam);

    auto mixed = pointAt(
        "first and last lights plus emission", 1.0f, {111, 89, 153}, 0.5f
    );
    mixed.intensity = 0.25f;
    mixed.surface.emissiveRadiance = {0.125f, 0.25f, 0.5f};
    for (auto [dirs, points] :
         {std::pair{8, 64}, std::pair{12, 64}, std::pair{8, 80},
          std::pair{64, 128}}) {
        SCOPED_TRACE(points);
        Config::Renderer config;
        config.maxDirectionalLights = dirs;
        config.maxPointLights = points;
        check(mixed, config, true);
    }
}

}  // namespace
