#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>
#include <kcore/io/FileSystem.hh>
#include <memory>
#include <ranges>
#include <span>
#include <utility>

#include "MetalReadbackRecorder.hh"
#include "PassSequence.hh"
#include "starlight/asset/loaders/ShaderLoader.hh"
#include "starlight/geometry/Vertex.hh"
#include "starlight/platform/metal/Metal.hh"
#include "starlight/platform/metal/MetalFrameTextures.hh"
#include "starlight/platform/metal/MetalRenderPassRecorder.hh"
#include "starlight/platform/metal/MetalResourcePool.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/frame/DrawParameters.hh"
#include "starlight/renderer/frame/ForwardRenderPath.hh"
#include "starlight/renderer/lighting/MetallicRoughnessParameters.hh"

namespace {
using namespace sl;

constexpr u32 size = 33;
constexpr u32 center = size / 2;
constexpr PrimitiveHandle wall{0, 1};
constexpr PrimitiveHandle floorPlane{1, 1};

struct LightingSamples {
    f32 contact;
    f32 openSurface;
    f32 slab;
};

Result<DeviceBufferHandle> uploadPlane(
    MetalResourcePool& resources, f32 distance, f32 right
) {
    const Vec3f normal{0, 0, 1};
    // A front-facing plane covers the viewport. The raised slab ends at x=0.
    const std::array triangle{
        Vertex3{{-6, -6, -distance}, normal, {}, {1, 0, 0, 1}},
        Vertex3{{right, -6, -distance}, normal, {}, {1, 0, 0, 1}},
        Vertex3{{right, 12, -distance}, normal, {}, {1, 0, 0, 1}},
    };
    Bytes bytes(sizeof(triangle));
    std::memcpy(bytes.data(), triangle.data(), bytes.size());
    return resources.createBuffer(
        {.usage = DeviceBufferUsage::vertexBuffer, .bytes = std::move(bytes)}
    );
}

Result<void> encode(
    MetalResourcePool& resources, RenderPassEncoder& encoder,
    const PassPlan& pass, std::span<const FrameTextureBinding> bindings,
    DeviceBufferHandle plane, DeviceBufferHandle slab
) {
    const auto formats = encoder.attachmentFormats();
    if (not formats) {
        return Error::unexpected(formats.error());
    }
    const auto& list = pass.drawLists.front();
    for (const auto& item : list.draws->groups) {
        const auto pipeline = resources.createGraphicsPipeline({
            .attachmentFormats = *formats,
            .shader = item.shader,
            .vertexLayout = Vertex3::layout(),
            .depth = list.depth,
        });
        if (not pipeline) {
            return Error::unexpected(pipeline.error());
        }
        if (const auto r = encoder.setPipeline(*pipeline); not r) {
            return r;
        }
        const auto vertices =
            item.primitives.front().primitive == wall ? slab : plane;
        if (const auto r = encoder.setVertexBuffer({.handle = vertices});
            not r) {
            return r;
        }
        const auto& shader = resources.getShader(item.shader)->description();
        const DrawParameters::PassInputs inputs{
            .parameters = pass.parameters, .textures = bindings
        };
        if (const auto r = DrawParameters::bind(encoder, shader, item, inputs);
            not r) {
            return r;
        }
        if (const auto r = encoder.draw(3); not r) {
            return r;
        }
    }
    return {};
}

TEST(MetalAmbientOcclusion, ReducesOnlyNearbyIndirectLighting) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto device = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (not device || not device->supportsFamily(MTL::GPUFamilyMetal3)) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    constexpr std::array files{
        STARLIGHT_AMBIENT_DEPTH_SHADER,
        STARLIGHT_METALLIC_ROUGHNESS_SHADER,
        STARLIGHT_METALLIC_ROUGHNESS_AO_SHADER,
        STARLIGHT_METALLIC_ROUGHNESS_SHADOWED_SHADER,
        STARLIGHT_METALLIC_ROUGHNESS_SHADOWED_AO_SHADER,
        STARLIGHT_SHADOW_CASTER_SHADER
    };
    MetalContext context;
    MetalResourcePool resources{{}, context};
    std::array<ShaderHandle, files.size()> handles;
    for (auto [handle, file] : std::views::zip(handles, files)) {
        if (not kc::FileSystem{}.isFile(file)) {
            GTEST_SKIP() << "Compile " << file;
        }
        const auto description = ShaderLoader::loadShaderDescription(file);
        ASSERT_TRUE(description) << description.error().message();
        const auto shader = resources.createShader(*description);
        ASSERT_TRUE(shader) << shader.error().message();
        handle = *shader;
    }
    const auto& [depth, lit, ambient, shadowed, shadowedAmbient, caster] =
        handles;
    const auto lookup = [&](ShaderHandle h) {
        return &resources.getShader(h)->description();
    };
    const auto plane = uploadPlane(resources, 2, 6);
    const auto contact = uploadPlane(resources, 1.8f, 0);
    const auto distant = uploadPlane(resources, 0.6f, 0);
    const auto white = resources.createTexture(
        {.width = 1, .height = 1, .pixels = {255, 255, 255, 255}}
    );
    const auto sampler = resources.createSampler({});
    ASSERT_TRUE(plane && contact && distant && white && sampler);
    TextureUploadData cube{
        .width = 1,
        .height = 1,
        .format = TextureFormat::rgba16float,
        .shape = TextureShape::cube
    };
    for (u32 face = 0; face < cubeFaceCount; ++face) {
        cube.pixels.insert(
            cube.pixels.end(), {0, 0x38, 0, 0x38, 0, 0x38, 0, 0x3c}
        );
    }
    const auto environment = resources.createTexture(cube);
    ASSERT_TRUE(environment);
    const ShaderResourceDependencies material{
        .textures = {*white}, .samplers = {*sampler}
    };
    const auto makeGroup = [&](PrimitiveHandle primitive,
                               MetallicRoughnessParameters surface) {
        return DrawGroup{
            .primitives = {{.primitive = primitive}},
            .shader = lit,
            .parameters =
                {
                    ShaderParameterBlock::fromValue(
                        "transform", TransformParameters{}
                    ),
                    ShaderParameterBlock::fromValue("baseColor", Vec4f{1.0f}),
                    ShaderParameterBlock::fromValue(
                        "draw", Vec4u{white->id, sampler->id, 0, 0}
                    ),
                    ShaderParameterBlock::fromValue(
                        "surfaceMaps", SurfaceMapParameters{}
                    ),
                    ShaderParameterBlock::fromValue("normalMap", Vec4u{}),
                    ShaderParameterBlock::fromValue(
                        "metallicRoughnessMap", Vec4u{}
                    ),
                    ShaderParameterBlock::fromValue("emissiveMap", Vec4u{}),
                    ShaderParameterBlock::fromValue(
                        Str{MetallicRoughnessParameters::blockName}, surface
                    ),
                },
            .sampledResources = material,
            .castsShadows = primitive == floorPlane
        };
    };

    auto* description = MTL::TextureDescriptor::texture2DDescriptor(
        MTL::PixelFormatRGBA16Float, size, size, false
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
    const auto sceneDepth =
        resources.createDepthTexture({.width = size, .height = size});
    ASSERT_TRUE(sceneDepth);
    auto* attachment = pass->depthAttachment();
    attachment->setTexture(resources.getTexture(*sceneDepth));
    attachment->setClearDepth(1.0);
    attachment->setLoadAction(MTL::LoadActionClear);
    attachment->setStoreAction(MTL::StoreActionDontCare);

    const CameraMatrices camera{
        .viewToClip =
            glm::perspectiveRH_ZO(glm::half_pi<f32>(), 1.0f, 0.1f, 10.0f),
    };
    const ForwardShadowSettings shadows{
        .rigidDepth = caster,
        .shaders = {{lit, {.supportsRigidDepth = true, .receiver = shadowed}}},
        .coverage = {.shadowDistance = 8.0f, .casterReach = 2.0f},
        .resolution = 64,
    };
    MetalFrameTextures textures{resources};
    const auto render = [&](RenderScene scene, DeviceBufferHandle slab,
                            f32 strength,
                            bool useShadows) -> Result<LightingSamples> {
        ForwardRenderPathBuilder builder;
        builder.useToneMapping({.shader = lit, .fullscreenTriangle = {2, 1}})
            .enableAmbientOcclusion(
                {.depthShader = depth,
                 .receivers = {{lit, ambient}, {shadowed, shadowedAmbient}},
                 .radius = 1.0f,
                 .strength = strength}
            );
        if (useShadows) {
            builder.enableShadows(shadows);
        }
        auto path = builder.build();
        if (not path) {
            return Error::unexpected(path.error());
        }

        auto frame = (*path)->prepare(
            {
                .scene = std::move(scene),
                .views =
                    {{.target = SurfaceHandle{0},
                      .camera = camera,
                      .drawableSize = {size, size}}},
                .resources = material,
            },
            {.lookupShader = lookup}
        );
        if (not frame) {
            return Error::unexpected(frame.error());
        }

        // Inspect linear lighting before the final tone mapping draw.
        if (frame->passes.size() < 2) {
            return Error::unexpected(
                ErrorCode::renderEncodingFailed,
                "Expected opaque and tone mapping passes"
            );
        }
        frame->passes.pop_back();
        auto& opaque = frame->passes.back();
        if (opaque.description.colorAttachments.empty() ||
            opaque.drawLists.empty() || not opaque.drawLists.front().draws) {
            return Error::unexpected(
                ErrorCode::renderEncodingFailed,
                "Missing opaque draw or color target"
            );
        }
        opaque.description.colorAttachments.front().target = SurfaceHandle{0};

        const auto expected = useShadows ? shadowedAmbient : ambient;
        if (strength > 0) {
            const auto& groups = opaque.drawLists.front().draws->groups;
            if (groups.empty() || groups.front().shader != expected) {
                return Error::unexpected(
                    ErrorCode::renderEncodingFailed,
                    "Unexpected ambient occlusion receiver"
                );
            }
        }

        test::PassSequence graph;
        for (const auto& drawPass : frame->passes) {
            graph.addRenderPass(
                drawPass.description,
                [&, plan = drawPass](
                    RenderPassEncoder& encoder,
                    std::span<const FrameTextureBinding> bindings
                ) {
                    return encode(
                        resources, encoder, plan, bindings, *plane, slab
                    );
                }
            );
        }
        auto* commands = context.commandQueue().commandBuffer();
        MetalRenderPassRecorder recorder{resources, commands, textures};
        test::ReadbackPassRecorder readback{
            recorder, resources, *commands, *pass
        };
        const auto recorded =
            graph.record(readback, frame->depthTextures, frame->colorTextures);
        if (not recorded) {
            return Error::unexpected(recorded.error());
        }

        textures.finishRecording();
        commands->commit();
        commands->waitUntilCompleted();
        if (commands->status() != MTL::CommandBufferStatusCompleted) {
            return Error::unexpected(
                ErrorCode::renderEncodingFailed,
                "Ambient occlusion command buffer failed"
            );
        }

        using Pixel = std::array<u16, 4>;
        std::array<Pixel, size * size> pixels;
        target->getBytes(
            pixels.data(), size * sizeof(Pixel), MTL::Region(0, 0, size, size),
            0
        );
        const auto red = [&](u32 column) {
            return glm::unpackHalf1x16(pixels[size / 2 * size + column][0]);
        };
        // Just beyond the slab, outside the radius and on the slab itself.
        return LightingSamples{
            .contact = red(center + 1),
            .openSurface = red(center + 12),
            .slab = red(center - 1),
        };
    };

    const auto compare = [&](RenderScene scene, bool useShadows,
                             bool occluded) {
        const auto off = render(scene, *contact, 0, useShadows);
        ASSERT_TRUE(off) << off.error().message();
        const auto on = render(scene, *contact, 1, useShadows);
        ASSERT_TRUE(on) << on.error().message();

        EXPECT_GT(off->contact, 0.01f);
        EXPECT_NEAR(on->openSurface, off->openSurface, 0.002f);
        EXPECT_NEAR(on->slab, off->slab, 0.002f);
        if (occluded) {
            EXPECT_LT(on->contact, 0.96f * off->contact);
        } else {
            EXPECT_NEAR(on->contact, off->contact, 0.002f);
        }
    };
    RenderScene scene{
        .drawGroups = {makeGroup(floorPlane, {}), makeGroup(wall, {})}
    };
    scene.diffuseIrradiance.coefficients[0] = Vec3f{5};
    compare(scene, false, true);

    const auto separated = render(scene, *distant, 1, false);
    ASSERT_TRUE(separated) << separated.error().message();
    EXPECT_GT(separated->openSurface, 0.01f);
    EXPECT_NEAR(separated->contact, separated->openSurface, 0.002f);

    // A tilted plane has a depth gradient but no nearby occluder.
    auto slope = scene;
    slope.drawGroups.pop_back();
    const Mat4f identity{1.0f};
    const auto rotation =
        glm::rotate(identity, glm::radians(24.0f), Vec3f{0, 1, 0});
    const auto model = glm::translate(identity, Vec3f{0, 0, -2}) * rotation *
                       glm::translate(identity, Vec3f{0, 0, 2});
    const auto transform = TransformParameters::fromModelToWorld(model);
    ASSERT_TRUE(transform);
    slope.drawGroups.front().parameters.front() =
        ShaderParameterBlock::fromValue("transform", *transform);
    compare(slope, false, false);

    scene.directionalLights.push_back(
        std::make_shared<const DirectionalLight>(
            DirectionalLight{.directionTo = {0, 0, 1}, .intensity = 0.25f}
        )
    );
    compare(scene, true, true);
    scene.diffuseIrradiance = {};
    compare(scene, true, false);
    scene.directionalLights.clear();
    scene.drawGroups.front() =
        makeGroup(floorPlane, {.emissiveRadiance = {0.3f, 0, 0}});
    compare(scene, false, false);
    scene.specularEnvironment =
        SpecularEnvironment{.texture = *environment, .sampler = *sampler};
    for (const f32 roughness : {0.0f, 1.0f}) {
        scene.drawGroups.front() = makeGroup(
            floorPlane, {.perceptualRoughness = roughness, .metallic = 1}
        );
        compare(scene, false, roughness > 0);
    }
}

}  // namespace
