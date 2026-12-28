#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <gtest/gtest.h>

#include <QApplication>
#include <QCheckBox>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QToolButton>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <kcore/io/FileSystem.hh>
#include <memory>
#include <utility>
#include <vector>

#include "EditorRenderResources.hh"
#include "ModelFixture.hh"
#include "RenderSettings.hh"
#include "ShaderFixture.hh"
#include "panels/InspectorWidget.hh"
#include "project/Project.hh"
#include "project/ProjectAssets.hh"
#include "project/ProjectScenes.hh"
#include "scene/SceneDocument.hh"
#include "scene/SceneSession.hh"
#include "starlight/app/Application.hh"
#include "starlight/platform/metal/MetalRenderSurfaceProvider.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/scene/Scene.hh"
#include "starlight/scene/SceneResourceLoader.hh"
#include "starlight/scene/SceneSerializer.hh"
#include "viewport/GizmoLayout.hh"
#include "viewport/GizmoToolbar.hh"
#include "viewport/ViewportCamera.hh"
#include "viewport/ViewportPicker.hh"
#include "viewport/ViewportWidget.hh"

@interface ModelReadbackLayer : CAMetalLayer
@property(atomic, strong) id<CAMetalDrawable> capturedDrawable;
@end

@implementation ModelReadbackLayer
- (id<CAMetalDrawable>)nextDrawable {
    id<CAMetalDrawable> drawable = [super nextDrawable];
    self.capturedDrawable = drawable;
    return drawable;
}
@end

namespace sl::editor {
namespace {

constexpr Vec2u extent{128, 128};
using Pixel = std::array<u8, 4>;

// MetalResourcePool configures the drawable as BGRA8Unorm_sRGB.
constexpr size_t blueChannel = 0;
constexpr size_t greenChannel = 1;
constexpr size_t redChannel = 2;
constexpr std::array colorChannels{blueChannel, greenChannel, redChannel};
constexpr int differenceThreshold = 15;
constexpr int darkThreshold = 12;
constexpr int redDominanceThreshold = 25;

struct CapturedFrame {
    std::vector<Pixel> pixels;

    size_t differentPixels(const CapturedFrame& other) const {
        size_t count = 0;
        for (size_t i = 0; i < pixels.size(); ++i) {
            int difference = 0;
            for (const auto channel : colorChannels) {
                difference += std::abs(int(pixels[i][channel]) - int(other.pixels[i][channel]));
            }
            count += difference > differenceThreshold;
        }
        return count;
    }

    size_t darkPixels() const {
        return std::ranges::count_if(pixels, [](const Pixel& pixel) {
            return int(pixel[blueChannel]) + int(pixel[greenChannel]) + int(pixel[redChannel]) <
                   darkThreshold;
        });
    }

    size_t redPixels() const {
        return std::ranges::count_if(pixels, [](const Pixel& pixel) {
            const auto red = int(pixel[redChannel]);
            return red > int(pixel[blueChannel]) + redDominanceThreshold &&
                   red > int(pixel[greenChannel]) + redDominanceThreshold;
        });
    }
};

class ReadbackSurface final : public MetalRenderSurfaceProvider {
   public:
    explicit ReadbackSurface(ModelReadbackLayer* layer) : m_layer(layer) {}
    CA::MetalLayer* getLayer() override { return (__bridge CA::MetalLayer*)m_layer; }

   private:
    ModelReadbackLayer* m_layer;
};

struct ReadbackOptions {
    std::function<Result<void>()> afterAcceptance;
    Opt<EntityView> selection;
    GizmoLayout overlay{};
};

Result<CapturedFrame> drawAndRead(
    Application& application, const Scene& scene, const ViewportCamera& camera,
    const EditorRenderResources& resources, const ReadbackOptions& options = {}
) {
    auto* layer = [ModelReadbackLayer layer];
    layer.framebufferOnly = NO;
    layer.allowsNextDrawableTimeout = YES;
    layer.drawableSize = CGSizeMake(extent.x, extent.y);
    auto renderer = application.renderer();
    const auto surface = renderer.attachSurface(std::make_shared<ReadbackSurface>(layer));
    if (not surface) {
        return Error::unexpected(surface.error());
    }
    const auto drawn = application.draw(
        *surface, extent, scene, camera.camera(),
        {.clearColor = {0.025f, 0.045f, 0.075f, 1.0f},
         .path = resources.gizmoPath(options.overlay),
         .boundingBoxes = resources.boundingBoxOptions(options.selection)}
    );
    Result<void> edit;
    if (drawn && *drawn == DrawOutcome::accepted && options.afterAcceptance) {
        edit = options.afterAcceptance();
    }
    // Detachment drains queued frames and waits for GPU completion.
    const auto detached = renderer.detachSurface(*surface);
    if (not detached) {
        return Error::unexpected(detached.error());
    }
    if (not drawn) {
        return Error::unexpected(drawn.error());
    }
    if (not edit) {
        return Error::unexpected(edit.error());
    }
    if (*drawn != DrawOutcome::accepted) {
        return Error::unexpected(ErrorCode::deviceOperationFailed, "Editor frame was not accepted");
    }
    id<MTLTexture> texture = layer.capturedDrawable.texture;
    if (not texture) {
        return Error::unexpected(
            ErrorCode::renderSurfaceNotDrawable, "No readable Metal drawable was acquired"
        );
    }
    constexpr size_t rowBytes = extent.x * sizeof(Pixel);
    constexpr size_t byteCount = rowBytes * extent.y;
    id<MTLDevice> device = texture.device;
    id<MTLBuffer> buffer = [device newBufferWithLength:byteCount
                                               options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLCommandBuffer> commands = [queue commandBuffer];
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    if (not buffer || not blit) {
        return Error::unexpected(
            ErrorCode::deviceOperationFailed, "Could not allocate Metal readback resources"
        );
    }
    [blit copyFromTexture:texture
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(extent.x, extent.y, 1)
                        toBuffer:buffer
               destinationOffset:0
          destinationBytesPerRow:rowBytes
        destinationBytesPerImage:byteCount];
    [blit endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    if (commands.status != MTLCommandBufferStatusCompleted) {
        return Error::unexpected(
            ErrorCode::deviceOperationFailed, "Metal drawable readback failed"
        );
    }
    CapturedFrame frame{.pixels = std::vector<Pixel>(extent.x * extent.y)};
    std::memcpy(frame.pixels.data(), buffer.contents, byteCount);
    return frame;
}

TEST(ModelViewport, SwitchesToolsAndCancelsNativeDrags) {
    if (QGuiApplication::platformName() != "cocoa" || not MTLCreateSystemDefaultDevice()) {
        GTEST_SKIP() << "Requires native viewport";
    }
    Config config;
    config.paths.assets = kc::Path{SL_EDITOR_TEST_ASSET_DIR};
    Application app{config};

    SceneSession session{.1f};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const auto selected = session.selectedEntity();
    ASSERT_TRUE(selected);
    const auto target = *selected;

    auto resources = EditorRenderResources::create(app.assets(), test::testModelShader, .1f);
    ASSERT_TRUE(resources);
    ASSERT_TRUE(resources->hasGizmo());

    GizmoToolbar toolbar;
    auto tools = toolbar.findChildren<QToolButton*>();
    ASSERT_EQ(tools.size(), 4);

    auto window = std::make_unique<ViewportWidget>(app, session, &*resources, nullptr);
    auto& viewport = *window;
    viewport.bindToolbar(toolbar);
    viewport.resize(640, 480);
    viewport.show();
    QApplication::processEvents();

    const auto send = [&](QEvent::Type type, QPointF point,
                          Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QMouseEvent mouse{
            type,
            point,
            viewport.mapToGlobal(point),
            type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
            type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
            modifiers
        };
        QApplication::sendEvent(&viewport, &mouse);
    };

    const QPointF press{396, 240}, end{448, 240};
    const auto revision = session.revision();
    const auto startDrag = [&] {
        send(QEvent::MouseButtonPress, press);
        send(QEvent::MouseMove, end);
        EXPECT_FALSE(toolbar.isEnabled());
    };

    startDrag();
    const auto translated = session.transformValues(target);
    ASSERT_TRUE(translated);
    EXPECT_GT(translated->position.x, 0);

    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&viewport, &escape);
    send(QEvent::MouseButtonRelease, end);
    EXPECT_TRUE(toolbar.isEnabled());
    EXPECT_EQ(session.transformValues(target), TransformValues{});

    for (auto type : {QEvent::FocusOut, QEvent::UngrabMouse, QEvent::WindowDeactivate}) {
        startDrag();
        QEvent loss(type);
        QApplication::sendEvent(&viewport, &loss);
        EXPECT_EQ(session.transformValues(target), TransformValues{});
        EXPECT_EQ(session.revision(), revision);
    }

    tools[2]->click();
    startDrag();
    send(QEvent::MouseButtonRelease, end);
    const auto scaled = session.transformValues(target);
    ASSERT_TRUE(scaled);
    EXPECT_GT(scaled->scale.x, 1);
    EXPECT_EQ(scaled->position, Vec3f(0));
    EXPECT_EQ(session.revision(), revision + 1);

    tools[1]->click();
    const auto view = ViewportCamera{}.projection({640, 480}, {640, 480});
    ASSERT_TRUE(view);
    const auto layout = GizmoLayout::make(*scaled, *view, GizmoMode::rotate, GizmoSpace::world);
    const auto diagonal = layout.radius * .707f;
    const auto a = view->project({diagonal, diagonal, 0});
    const auto b = view->project({-diagonal, diagonal, 0});
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);

    send(QEvent::MouseButtonPress, {a->x, a->y});
    send(QEvent::MouseMove, {b->x, b->y});
    send(QEvent::MouseButtonRelease, {b->x, b->y});
    const auto rotated = session.transformValues(target);
    ASSERT_TRUE(rotated);
    EXPECT_NEAR(rotated->rotationDegrees.z, 90, 2);
    EXPECT_EQ(session.revision(), revision + 2);

    tools[0]->click();
    startDrag();
    QWidget host;
    viewport.setParent(&host);
    EXPECT_EQ(session.revision(), revision + 2);
    EXPECT_TRUE(toolbar.isEnabled());

    host.resize(640, 480);
    viewport.show();
    host.show();
    host.activateWindow();
    QApplication::processEvents();

    // A pending Inspector edit must become the rollback baseline.
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    ProjectAssets catalog{kc::Path{directory.path().toStdString()}};
    InspectorWidget inspector(session, catalog);
    inspector.setParent(&host);
    inspector.show();
    auto* field = inspector.findChild<QLineEdit*>("positionX");
    ASSERT_TRUE(field);
    field->setFocus(Qt::TabFocusReason);
    ASSERT_TRUE(field->hasFocus());
    field->selectAll();
    field->insert("0.02");

    send(QEvent::MouseButtonPress, press);
    EXPECT_FALSE(toolbar.isEnabled());
    const auto baseline = session.transformValues(target);
    ASSERT_TRUE(baseline);
    EXPECT_FLOAT_EQ(baseline->position.x, .02f);

    send(QEvent::MouseMove, end);
    const auto dragged = session.transformValues(target);
    ASSERT_TRUE(dragged);
    EXPECT_GT(dragged->position.x, .02f);

    window.reset();
    const auto restored = session.transformValues(target);
    ASSERT_TRUE(restored);
    EXPECT_FLOAT_EQ(restored->position.x, .02f);
    EXPECT_EQ(session.revision(), revision + 3);
    EXPECT_TRUE(session.selectEntity({}));
}

TEST(ModelViewport, ClicksOnReleaseAndPreservesSelectionDuringNavigation) {
    if (QGuiApplication::platformName() != QStringLiteral("cocoa") ||
        not MTLCreateSystemDefaultDevice()) {
        GTEST_SKIP() << "Requires the native Metal viewport";
    }
    Application app{Config{}};
    SceneSession session{0.1f};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::boundingBox));
    const auto target = session.selectedEntity();
    ASSERT_TRUE(session.selectEntity({}));
    const auto revision = session.revision();
    ViewportWidget viewport{app, session, nullptr, nullptr};
    viewport.resize(640, 480);
    viewport.show();
    QApplication::processEvents();

    const QPointF center{320, 240};
    const QPointF corner{5, 5};
    const auto send = [&](QEvent::Type type, QPointF point,
                          Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QMouseEvent mouse{
            type,
            point,
            viewport.mapToGlobal(point),
            type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
            type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
            modifiers
        };
        QApplication::sendEvent(&viewport, &mouse);
    };
    send(QEvent::MouseButtonPress, center);
    EXPECT_FALSE(session.selectedEntity());
    send(QEvent::MouseButtonRelease, center + QPointF{1, 1});
    EXPECT_EQ(session.selectedEntity(), target);
    for (const auto modifier : {Qt::NoModifier, Qt::ShiftModifier}) {
        send(QEvent::MouseButtonPress, corner, modifier);
        send(QEvent::MouseMove, corner + QPointF{40, 24}, modifier);
        send(QEvent::MouseMove, corner, modifier);
        send(QEvent::MouseButtonRelease, corner, modifier);
        EXPECT_EQ(session.selectedEntity(), target);
    }
    send(QEvent::MouseButtonPress, corner, Qt::ControlModifier);
    send(QEvent::MouseButtonRelease, corner, Qt::ControlModifier);
    EXPECT_EQ(session.selectedEntity(), target);
    send(QEvent::MouseButtonPress, corner);
    QEvent lost{QEvent::UngrabMouse};
    QApplication::sendEvent(&viewport, &lost);
    send(QEvent::MouseButtonRelease, corner);
    EXPECT_EQ(session.selectedEntity(), target);
    send(QEvent::MouseButtonPress, {1, 1});
    send(QEvent::MouseButtonRelease, {-1, 1});
    EXPECT_EQ(session.selectedEntity(), target);
    send(QEvent::MouseButtonPress, corner);
    send(QEvent::MouseButtonRelease, corner);
    EXPECT_FALSE(session.selectedEntity());
    EXPECT_EQ(session.revision(), revision);
    send(QEvent::MouseButtonPress, corner);
    ASSERT_TRUE(session.addEntity());
    const auto created = session.selectedEntity();
    send(QEvent::MouseButtonRelease, corner);
    EXPECT_EQ(session.selectedEntity(), created);

    const QPointF shifted = center + QPointF{160, 0};
    send(QEvent::MouseButtonPress, center, Qt::ShiftModifier);
    send(QEvent::MouseMove, shifted, Qt::ShiftModifier);
    send(QEvent::MouseButtonRelease, shifted, Qt::ShiftModifier);
    send(QEvent::MouseButtonPress, center);
    send(QEvent::MouseButtonRelease, center);
    EXPECT_FALSE(session.selectedEntity());

    send(QEvent::MouseButtonPress, shifted);
    send(QEvent::MouseButtonRelease, shifted);
    ASSERT_EQ(session.selectedEntity(), target);
    send(QEvent::MouseButtonDblClick, shifted);
    send(QEvent::MouseButtonRelease, shifted);
    ASSERT_TRUE(session.selectEntity({}));
    send(QEvent::MouseButtonPress, center);
    send(QEvent::MouseButtonRelease, center);
    EXPECT_EQ(session.selectedEntity(), target);
}

TEST(ModelViewport, RendersAuthoredModelsAndTransformChanges) {
    constexpr size_t minimumModelPixels = 500;
    constexpr size_t minimumAppearanceChangePixels = 100;
    constexpr size_t minimumRedPixels = 50;
    constexpr size_t minimumTransformChangePixels = 50;

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (not device || not[device supportsFamily:MTLGPUFamilyMetal3]) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    Config config;
    config.paths.assets = kc::Path{SL_EDITOR_TEST_ASSET_DIR};
    const kc::FileSystem files;
    for (const Str shader :
         {test::testModelShader, "shaders/shadow_caster.metallib",
          "shaders/metallic_roughness_shadowed.metallib",
          "shaders/postprocess/tone_mapping.metallib"}) {
        if (not files.isFile(kc::Path::join(config.paths.assets, shader))) {
            GTEST_SKIP() << "Compile the bundled editor shaders";
        }
    }
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const kc::Path root{directory.path().toStdString()};
    ASSERT_TRUE(test::ModelFixture::write(kc::Path::join(root, "binary.glb")));
    ASSERT_TRUE(test::ModelFixture::write(kc::Path::join(root, "relative/model.gltf")));
    ProjectAssets catalog{root};
    catalog.refresh();
    const auto binary = catalog.findByPath("binary.glb");
    const auto relative = catalog.findByPath("relative/model.gltf");
    ASSERT_TRUE(binary && relative);

    Application application{config};
    constexpr f32 pointShadowNearPlane = 0.1f;
    const auto resources = EditorRenderResources::create(
        application.assets(), test::testModelShader, pointShadowNearPlane
    );
    ASSERT_TRUE(resources) << resources.error().message();
    SceneSession session{
        pointShadowNearPlane, config.renderer,
        SceneAssetLoadContext{
            application.assets(),
            [&catalog](const AssetGuid& guid, AssetKind expected) {
                return catalog.resolve(guid, expected);
            },
            test::testModelShader
        }
    };
    ViewportCamera camera;
    const auto empty = drawAndRead(application, session.scene(), camera, *resources);
    if (not empty && empty.error().code() == ErrorCode::renderSurfaceNotDrawable) {
        GTEST_SKIP() << empty.error().message();
    }
    ASSERT_TRUE(empty) << empty.error().message();
    EXPECT_EQ(empty->darkPixels(), 0u);
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto modelEntity = *session.selectedEntity();
    ASSERT_TRUE(session.addModel(modelEntity, PrimitiveShape::cube));
    const auto dark = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(dark) << dark.error().message();
    EXPECT_GT(dark->darkPixels(), minimumModelPixels);
    EXPECT_GT(dark->differentPixels(*empty), minimumModelPixels);

    const auto projection = camera.projection(Vec2f{extent}, extent);
    ASSERT_TRUE(projection);
    const auto center = projection->pickSegment(Vec2f{extent} * 0.5f);
    ASSERT_TRUE(center);
    ASSERT_TRUE(session.selectEntity({}));
    ASSERT_TRUE(ViewportPicker::selectAt(session, *center));
    EXPECT_EQ(session.selectedEntity(), modelEntity);

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectedEntity());
    const auto light = *session.selectedEntity();
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    ASSERT_TRUE(session.setTransform(light, {.position = {0.6f, 1.0f, 1.7f}}));
    const auto lit = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(lit) << lit.error().message();
    EXPECT_GT(lit->differentPixels(*dark), minimumAppearanceChangePixels);

    ASSERT_TRUE(session.selectEntity(modelEntity));
    ASSERT_TRUE(session.setModel(modelEntity, PrimitiveShape::sphere));
    const auto sphere = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(sphere) << sphere.error().message();
    EXPECT_GT(sphere->differentPixels(*empty), minimumModelPixels);
    EXPECT_GT(sphere->differentPixels(*lit), minimumAppearanceChangePixels);

    ASSERT_TRUE(session.setModel(modelEntity, binary->guid));
    const auto glb = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(glb) << glb.error().message();
    EXPECT_GT(glb->redPixels(), minimumRedPixels);
    ASSERT_TRUE(session.setModel(modelEntity, relative->guid));
    const auto gltf = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(gltf) << gltf.error().message();
    EXPECT_GT(gltf->redPixels(), minimumRedPixels);
    ASSERT_TRUE(session.selectEntity({}));
    ASSERT_TRUE(ViewportPicker::selectAt(session, *center));
    EXPECT_EQ(session.selectedEntity(), modelEntity);

    const auto& nodes = modelEntity.get<ModelComponent>().model->nodes();
    ASSERT_EQ(nodes.size(), 2u);
    const auto local = nodes[1].localToParent;
    EXPECT_EQ(Vec3f(local[3]), (Vec3f{0.1f, 0.2f, 0}));

    TransformValues values{.position = {0.35f, 0, 0}};
    ASSERT_TRUE(session.setTransform(modelEntity, values));
    const auto moved = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(moved) << moved.error().message();
    EXPECT_GT(moved->differentPixels(*gltf), minimumTransformChangePixels);
    values.rotationDegrees.z = 30.0f;
    ASSERT_TRUE(session.setTransform(modelEntity, values));
    const auto rotated = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(rotated) << rotated.error().message();
    EXPECT_GT(rotated->differentPixels(*moved), minimumTransformChangePixels);
    values.scale = {0.6f, 1.4f, 1.0f};
    ASSERT_TRUE(session.setTransform(modelEntity, values));
    const auto scaled = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(scaled) << scaled.error().message();
    EXPECT_GT(scaled->differentPixels(*rotated), minimumTransformChangePixels);
    EXPECT_EQ(modelEntity.get<ModelComponent>().model->nodes()[1].localToParent, local);

    // Imported triangles cast shadows. Offset the light to the left so the
    // shadow falls to the right of the triangle on the white receiver.
    ASSERT_TRUE(session.setTransform(modelEntity, {.scale = {0.55f, 0.55f, 0.55f}}));
    ASSERT_TRUE(session.addEntity());
    const auto receiver = *session.selectedEntity();
    ASSERT_TRUE(session.addModel(receiver, PrimitiveShape::cube));
    ASSERT_TRUE(session.setTransform(receiver, {.position = {0, 0, -0.9f}, .scale = {4, 4, 0.1f}}));
    ASSERT_TRUE(session.selectEntity(light));
    ASSERT_TRUE(session.setTransform(light, {.position = {-1.6f, 0, 2}}));
    auto point = light.get<PointLightComponent>();
    point.intensity = 18;
    point.range = 8;
    ASSERT_TRUE(session.setPointLight(light, point));
    const auto off = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(off);
    InspectorWidget inspector(session, catalog);
    auto* shadows = inspector.findChild<QCheckBox*>("castsShadows");
    ASSERT_NE(shadows, nullptr);
    shadows->click();
    const auto on = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(on);
    shadows->click();
    const auto restored = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(restored);
    EXPECT_EQ(off->differentPixels(*restored), 0u);
    size_t shadowPixels = 0;
    size_t stableLitPixels = 0;
    for (size_t i = 0; i < off->pixels.size(); ++i) {
        const int before = off->pixels[i][greenChannel];
        const int after = on->pixels[i][greenChannel];
        const auto x = i % extent.x;
        if (x > extent.x / 2 && before - after > differenceThreshold) {
            ++shadowPixels;
        }
        if (x < extent.x / 3 && before > 80 && before == after) {
            ++stableLitPixels;
        }
    }
    EXPECT_GT(shadowPixels, 50u);
    EXPECT_GT(stableLitPixels, 100u);

    ASSERT_TRUE(session.addComponent(ComponentKind::directionalLight));
    auto sun = *session.directionalLightValues(light);
    ASSERT_TRUE(sun.setAnglesDegrees(0, 0));
    ASSERT_TRUE(session.setDirectionalLight(light, sun));
    const auto daylight = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(daylight);
    EXPECT_GT(daylight->differentPixels(*restored), minimumAppearanceChangePixels);
    point.castsShadows = true;
    for (u32 i = 0; i <= config.renderer.maxPointShadowLights; ++i) {
        ASSERT_TRUE(session.addEntity());
        ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
        ASSERT_TRUE(session.setPointLight(*session.selectedEntity(), point));
    }
    const auto beforeSave = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(beforeSave);

    auto project = Project::create(directory.path(), "Scene project");
    ASSERT_TRUE(project);
    ProjectScenes scenes{project->rootDirectory().toStdString()};
    SceneDocument document(
        *project, scenes, session,
        SceneSerializer{
            application.assets(), [&catalog](const AssetGuid& guid, AssetKind expected) {
                return catalog.resolve(guid, expected);
            }
        }
    );
    ASSERT_TRUE(
        document.saveAs(document.revision(), {"scenes/model.scene", SceneWriteMode::createNew})
    );
    ASSERT_TRUE(document.newScene({document.revision()}));
    const auto blank = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(blank);
    EXPECT_GT(blank->differentPixels(*beforeSave), minimumModelPixels);
    ASSERT_TRUE(document.openScene("scenes/model.scene", {document.revision()}));
    const auto reopened = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(reopened);
    EXPECT_EQ(reopened->differentPixels(*beforeSave), 0u);
    const auto expired = modelEntity.read<ModelComponent>();
    ASSERT_FALSE(expired);
    EXPECT_EQ(expired.error().code(), kc::ErrorCode::invalidArgument);
}

TEST(ModelViewport, ProjectSkyboxChangesBackgroundAndDiffuseLightingTogether) {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (not device || not[device supportsFamily:MTLGPUFamilyMetal3]) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    Config config;
    config.paths.assets = kc::Path{SL_EDITOR_TEST_ASSET_DIR};
    const kc::FileSystem files;
    for (const Str shader :
         {test::testModelShader, "shaders/shadow_caster.metallib",
          "shaders/metallic_roughness_shadowed.metallib",
          "shaders/postprocess/tone_mapping.metallib", "shaders/sky/skybox.metallib"}) {
        if (not files.isFile(kc::Path::join(config.paths.assets, shader))) {
            GTEST_SKIP() << "Compile the bundled editor shaders";
        }
    }

    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const kc::Path root{directory.path().toStdString()};
    const auto writeHdr = [&](const Str& name, const std::array<Byte, 8>& bytes) {
        Str hdr = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
        hdr.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return files.writeFile(kc::Path::join(root, name), hdr);
    };
    ASSERT_TRUE(writeHdr("warm.hdr", {12, 3, 1, 134, 3, 1, 1, 134}));
    ASSERT_TRUE(writeHdr("cool.hdr", {1, 3, 12, 134, 1, 1, 3, 134}));
    ProjectAssets catalog{root};
    catalog.refresh();
    const auto warm = catalog.findByPath("warm.hdr");
    const auto cool = catalog.findByPath("cool.hdr");
    ASSERT_TRUE(warm && cool);

    Application application{config};
    constexpr f32 pointShadowNearPlane = 0.1f;
    const auto resources = EditorRenderResources::create(
        application.assets(), test::testModelShader, pointShadowNearPlane
    );
    ASSERT_TRUE(resources) << resources.error().message();
    SceneSession session{
        pointShadowNearPlane, config.renderer,
        SceneAssetLoadContext{
            application.assets(),
            [&catalog](const AssetGuid& guid, AssetKind expected) {
                return catalog.resolve(guid, expected);
            },
            test::testModelShader
        }
    };
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addModel(*session.selectedEntity(), PrimitiveShape::cube));
    ViewportCamera camera;
    const auto clear = drawAndRead(application, session.scene(), camera, *resources);
    if (not clear && clear.error().code() == ErrorCode::renderSurfaceNotDrawable) {
        GTEST_SKIP() << clear.error().message();
    }
    ASSERT_TRUE(clear) << clear.error().message();
    ASSERT_TRUE(session.setSkybox(warm->guid, session.revision()));
    const auto warmFrame =
        drawAndRead(application, session.scene(), camera, *resources, {.afterAcceptance = [&] {
                        return session.setSkybox(cool->guid, session.revision());
                    }});
    ASSERT_TRUE(warmFrame) << warmFrame.error().message();
    const auto coolFrame = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(coolFrame) << coolFrame.error().message();

    constexpr auto center = (extent.y / 2) * extent.x + extent.x / 2;
    constexpr auto corner = 4 * extent.x + 4;
    const auto intensity = [](const Pixel& pixel) {
        return int(pixel[redChannel]) + int(pixel[greenChannel]) + int(pixel[blueChannel]);
    };
    ASSERT_LT(intensity(clear->pixels[center]), darkThreshold);
    ASSERT_GT(intensity(clear->pixels[corner]), darkThreshold);
    EXPECT_NE(warmFrame->pixels[center], warmFrame->pixels[corner]);
    EXPECT_NE(coolFrame->pixels[center], coolFrame->pixels[corner]);
    for (const auto index : {center, corner}) {
        const auto& warmPixel = warmFrame->pixels[index];
        const auto& coolPixel = coolFrame->pixels[index];
        EXPECT_GT(int(warmPixel[redChannel]) - int(warmPixel[blueChannel]), differenceThreshold);
        EXPECT_GT(int(coolPixel[blueChannel]) - int(coolPixel[redChannel]), differenceThreshold);
    }
    EXPECT_GT(coolFrame->differentPixels(*warmFrame), extent.x * extent.y / 2);
    ASSERT_TRUE(camera.pan({3, 0}, extent.y));
    const auto translated = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(translated) << translated.error().message();
    for (auto channel : colorChannels) {
        EXPECT_NEAR(
            int(translated->pixels[corner][channel]), int(coolFrame->pixels[corner][channel]), 2
        );
    }
    ASSERT_TRUE(camera.orbit({240, 0}));
    const auto rotated = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(rotated) << rotated.error().message();
    EXPECT_GT(rotated->differentPixels(*translated), extent.x * extent.y / 4);

    ASSERT_TRUE(session.clearSkybox());
    const ViewportCamera initialCamera;
    const auto finalFrame = drawAndRead(application, session.scene(), initialCamera, *resources);
    ASSERT_TRUE(finalFrame) << finalFrame.error().message();
    EXPECT_EQ(finalFrame->differentPixels(*clear), 0u);
}

TEST(ModelViewport, RenderSettingsChangeExposureAndBloomAcrossAcceptedFrames) {
    constexpr size_t minimumChangedPixels = 500;
    constexpr size_t minimumHaloPixels = 20;
    constexpr int haloRedDifference = 5;

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (not device || not[device supportsFamily:MTLGPUFamilyMetal3]) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    Config config;
    config.paths.assets = kc::Path{SL_EDITOR_TEST_ASSET_DIR};
    const kc::FileSystem files;
    for (const Str shader :
         {test::testModelShader, "shaders/shadow_caster.metallib",
          "shaders/metallic_roughness_shadowed.metallib",
          "shaders/postprocess/tone_mapping.metallib", "shaders/postprocess/bloom_extract.metallib",
          "shaders/postprocess/bloom_blur.metallib"}) {
        if (not files.isFile(kc::Path::join(config.paths.assets, shader))) {
            GTEST_SKIP() << "Compile the bundled editor shaders";
        }
    }

    Application application{config};
    auto resources = EditorRenderResources::create(
        application.assets(), test::testModelShader, ForwardPointShadowSettings{}.nearPlane
    );
    ASSERT_TRUE(resources) << resources.error().message();
    ASSERT_TRUE(resources->bloomDiagnostic().empty()) << resources->bloomDiagnostic();

    Scene scene;
    const ViewportCamera camera;
    const auto draw = [&] { return drawAndRead(application, scene, camera, *resources); };
    const auto clear = draw();
    if (not clear && clear.error().code() == ErrorCode::renderSurfaceNotDrawable) {
        GTEST_SKIP() << clear.error().message();
    }
    ASSERT_TRUE(clear) << clear.error().message();

    auto batch = SceneResourceLoader{application.assets()}.load(
        {{"emissive",
          PrimitiveResource{
              .name = "Highlight",
              .shader = test::testModelShader,
              .emissiveRadiance = {8.0f, 4.0f, 2.0f}
          }}},
        scene.resources()
    );
    ASSERT_TRUE(batch) << batch.error().message();
    ASSERT_TRUE(scene.addResources(std::move(*batch)));
    const auto model = scene.resources().model("emissive");
    ASSERT_TRUE(model);
    ASSERT_TRUE(scene.addModel(*model));

    const auto baseline = draw();
    ASSERT_TRUE(baseline) << baseline.error().message();

    auto settings = resources->settings();
    settings.exposure = 0.125f;
    const auto accepted =
        drawAndRead(application, scene, camera, *resources, {.afterAcceptance = [&] {
                        return resources->apply(settings);
                    }});
    ASSERT_TRUE(accepted);
    EXPECT_EQ(accepted->differentPixels(*baseline), 0u);
    const auto dark = draw();
    ASSERT_TRUE(dark);
    EXPECT_GT(dark->differentPixels(*baseline), minimumChangedPixels);

    settings.exposure = 0.85f;
    settings.bloomEnabled = true;
    settings.bloomStrength = 1.0f;
    ASSERT_TRUE(resources->apply(settings));
    const auto glow = draw();
    ASSERT_TRUE(glow);
    size_t haloPixels = 0;
    for (size_t i = 0; i < glow->pixels.size(); ++i) {
        const auto redDifference =
            int(glow->pixels[i][redChannel]) - int(baseline->pixels[i][redChannel]);
        const bool backgroundBrightened =
            baseline->pixels[i] == clear->pixels[i] && redDifference > haloRedDifference;
        if (backgroundBrightened) {
            ++haloPixels;
        }
    }
    EXPECT_GT(haloPixels, minimumHaloPixels);

    settings.bloomStrength = 0.0f;
    ASSERT_TRUE(resources->apply(settings));
    const auto zero = draw();
    ASSERT_TRUE(zero);
    EXPECT_EQ(zero->differentPixels(*baseline), 0u);

    settings.bloomStrength = 1.0f;
    settings.hdrEnabled = false;
    ASSERT_TRUE(resources->apply(settings));
    const auto direct = draw();
    ASSERT_TRUE(direct);
    EXPECT_GT(direct->differentPixels(*glow), minimumChangedPixels);

    settings.hdrEnabled = true;
    ASSERT_TRUE(resources->apply(settings));
    const auto restored = draw();
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored->differentPixels(*glow), 0u);
}

TEST(ModelViewport, DrawsBoundingBoxesInBothOutputModes) {
    constexpr size_t minimumLinePixels = 30;

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (not device || not[device supportsFamily:MTLGPUFamilyMetal3]) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    Config config;
    config.paths.assets = kc::Path{SL_EDITOR_TEST_ASSET_DIR};
    Application application{config};
    auto resources = EditorRenderResources::create(
        application.assets(), test::testModelShader, ForwardPointShadowSettings{}.nearPlane
    );
    ASSERT_TRUE(resources) << resources.error().message();

    Scene scene;
    const auto entity = scene.createEntity();
    ASSERT_TRUE(entity);
    ASSERT_TRUE(entity->add<Transform>());
    ASSERT_TRUE(entity->add<BoundingBoxComponent>(CustomBounds{}));
    const ViewportCamera camera;
    const auto baseline = drawAndRead(application, scene, camera, *resources);
    if (not baseline && baseline.error().code() == ErrorCode::renderSurfaceNotDrawable) {
        GTEST_SKIP() << baseline.error().message();
    }
    ASSERT_TRUE(baseline) << baseline.error().message();

    auto batch = SceneResourceLoader{application.assets()}.load(
        {{"occluder",
          PrimitiveResource{
              .shape = PrimitiveShape::cube, .name = "Occluder", .shader = test::testModelShader
          }}},
        scene.resources()
    );
    ASSERT_TRUE(batch) << batch.error().message();
    ASSERT_TRUE(scene.addResources(std::move(*batch)));
    const auto model = scene.resources().model("occluder");
    ASSERT_TRUE(model);

    for (bool hdr : {true, false}) {
        auto settings = resources->settings();
        settings.hdrEnabled = hdr;
        settings.boundingBoxesEnabled = false;
        ASSERT_TRUE(resources->apply(settings));
        const auto off = drawAndRead(application, scene, camera, *resources);
        ASSERT_TRUE(off) << off.error().message();

        ASSERT_TRUE(resources->hasGizmo());
        const auto projection = camera.projection(Vec2f{extent}, extent);
        ASSERT_TRUE(projection);
        for (const auto mode : {GizmoMode::move, GizmoMode::rotate, GizmoMode::scale}) {
            const auto overlay = GizmoLayout::make({}, *projection, mode, GizmoSpace::world);
            const auto handles =
                drawAndRead(application, scene, camera, *resources, {.overlay = overlay});
            ASSERT_TRUE(handles) << handles.error().message();
            EXPECT_GT(handles->differentPixels(*off), minimumLinePixels);
        }

        const auto overlay = GizmoLayout::make({}, *projection, GizmoMode::move, GizmoSpace::world);
        settings.boundingBoxesEnabled = true;
        ASSERT_TRUE(resources->apply(settings));
        const auto on = drawAndRead(application, scene, camera, *resources);
        ASSERT_TRUE(on) << on.error().message();

        const auto both = drawAndRead(application, scene, camera, *resources, {.overlay = overlay});
        ASSERT_TRUE(both);
        EXPECT_GT(both->differentPixels(*on), minimumLinePixels);
        EXPECT_GT(on->differentPixels(*off), minimumLinePixels);

        const auto selected = drawAndRead(
            application, scene, camera, *resources, {.selection = entity->asReadOnly()}
        );
        ASSERT_TRUE(selected) << selected.error().message();
        EXPECT_GT(selected->differentPixels(*on), minimumLinePixels);

        if (hdr) {
            auto adjusted = settings;
            adjusted.exposure = 2.0f;
            adjusted.bloomEnabled = true;
            adjusted.shadowsEnabled = false;
            ASSERT_TRUE(resources->apply(adjusted));
            const auto postProcessed = drawAndRead(application, scene, camera, *resources);
            ASSERT_TRUE(postProcessed) << postProcessed.error().message();
            size_t linePixels = 0;
            for (size_t i = 0; i < on->pixels.size(); ++i) {
                if (on->pixels[i] != off->pixels[i]) {
                    ++linePixels;
                    EXPECT_EQ(postProcessed->pixels[i], on->pixels[i]);
                }
            }
            EXPECT_GT(linePixels, minimumLinePixels);
            ASSERT_TRUE(resources->apply(settings));
        }

        ASSERT_TRUE(entity->add<ModelComponent>(*model));
        ASSERT_TRUE(entity->set(BoundingBoxComponent{CustomBounds{{0, 0, 0}, Vec3f{0.1f}}}));
        settings.boundingBoxesEnabled = false;
        ASSERT_TRUE(resources->apply(settings));
        const auto opaque = drawAndRead(application, scene, camera, *resources);
        ASSERT_TRUE(opaque) << opaque.error().message();

        settings.boundingBoxesEnabled = true;
        ASSERT_TRUE(resources->apply(settings));
        const auto hidden = drawAndRead(application, scene, camera, *resources);
        ASSERT_TRUE(hidden) << hidden.error().message();
        EXPECT_EQ(hidden->differentPixels(*opaque), 0u);

        const auto foreground =
            drawAndRead(application, scene, camera, *resources, {.overlay = overlay});
        ASSERT_TRUE(foreground) << foreground.error().message();
        EXPECT_GT(foreground->differentPixels(*hidden), minimumLinePixels);

        ASSERT_TRUE(entity->remove<ModelComponent>());
        ASSERT_TRUE(entity->set(BoundingBoxComponent{CustomBounds{}}));
    }
}

TEST(ModelViewport, BuiltinModelsCastPointLightShadows) {
    constexpr size_t minimumShadowPixels = 50;
    constexpr size_t minimumStableLitPixels = 100;

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (not device || not[device supportsFamily:MTLGPUFamilyMetal3]) {
        GTEST_SKIP() << "A Metal 3 device is required";
    }
    Config config;
    config.paths.assets = kc::Path{SL_EDITOR_TEST_ASSET_DIR};
    const kc::FileSystem files;
    for (const Str shader :
         {test::testModelShader, "shaders/shadow_caster.metallib",
          "shaders/metallic_roughness_shadowed.metallib",
          "shaders/postprocess/tone_mapping.metallib"}) {
        if (not files.isFile(kc::Path::join(config.paths.assets, shader))) {
            GTEST_SKIP() << "Compile the bundled editor shaders";
        }
    }
    Application application{config};
    constexpr f32 pointShadowNearPlane = 0.1f;
    auto resources = EditorRenderResources::create(
        application.assets(), test::testModelShader, pointShadowNearPlane
    );
    ASSERT_TRUE(resources) << resources.error().message();
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    auto project = Project::create(directory.path(), "Shadow project");
    ASSERT_TRUE(project);
    ProjectScenes scenes{project->rootDirectory().toStdString()};
    ProjectAssets catalog{kc::Path{project->rootDirectory().toStdString()}};
    SceneSession session{
        pointShadowNearPlane, config.renderer,
        SceneAssetLoadContext{application.assets(), {}, test::testModelShader}
    };
    SceneDocument document(*project, scenes, session, SceneSerializer{application.assets()});

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addModel(*session.selectedEntity(), PrimitiveShape::cube));
    ASSERT_TRUE(session.addEntity());
    const auto receiver = *session.selectedEntity();
    ASSERT_TRUE(session.addModel(receiver, PrimitiveShape::cube));
    ASSERT_TRUE(session.setTransform(receiver, {.position = {0, -0.4f, 0}, .scale = {5, 0.1f, 4}}));
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    const auto light = *session.selectedEntity();
    ASSERT_TRUE(session.setTransform(light, {.position = {1, 0.9f, 0}}));
    auto point = light.get<PointLightComponent>();
    point.castsShadows = true;
    ASSERT_TRUE(session.setPointLight(light, point));
    ASSERT_TRUE(
        document.saveAs(document.revision(), {"scenes/shadows.scene", SceneWriteMode::createNew})
    );
    ASSERT_TRUE(document.newScene({document.revision()}));
    ASSERT_TRUE(document.openScene("scenes/shadows.scene", {document.revision()}));

    const auto lights = session.scene().entitiesWith<PointLightComponent>();
    ASSERT_EQ(lights.size(), 1u);
    ASSERT_TRUE(session.selectEntity(lights.front()));
    InspectorWidget inspector(session, catalog);
    auto* shadows = inspector.findChild<QCheckBox*>("castsShadows");
    ASSERT_NE(shadows, nullptr);
    ASSERT_TRUE(shadows->isChecked());

    ViewportCamera camera;
    ASSERT_TRUE(camera.orbit({0, 60}));
    const auto on = drawAndRead(application, session.scene(), camera, *resources);
    if (not on && on.error().code() == ErrorCode::renderSurfaceNotDrawable) {
        GTEST_SKIP() << on.error().message();
    }
    ASSERT_TRUE(on) << on.error().message();
    shadows->click();
    EXPECT_FALSE(shadows->isChecked());
    const auto off = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(off) << off.error().message();
    shadows->click();
    EXPECT_TRUE(shadows->isChecked());
    const auto restored = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(restored) << restored.error().message();

    size_t shadowPixels = 0;
    size_t stableLitPixels = 0;
    for (size_t i = 0; i < off->pixels.size(); ++i) {
        const int before = off->pixels[i][greenChannel];
        const int after = on->pixels[i][greenChannel];
        shadowPixels += before - after > differenceThreshold;
        stableLitPixels += before > 80 && before == after;
    }
    EXPECT_GT(shadowPixels, minimumShadowPixels);
    EXPECT_GT(stableLitPixels, minimumStableLitPixels);
    EXPECT_EQ(on->differentPixels(*restored), 0u);

    const bool wasDirty = document.isDirty();
    auto settings = resources->settings();
    settings.pointShadowsEnabled = false;
    ASSERT_TRUE(resources->apply(settings));
    const auto pointDisabled = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(pointDisabled);
    EXPECT_EQ(pointDisabled->differentPixels(*off), 0u);

    settings.pointShadowsEnabled = true;
    settings.shadowsEnabled = false;
    ASSERT_TRUE(resources->apply(settings));
    const auto allDisabled = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(allDisabled);
    EXPECT_EQ(allDisabled->differentPixels(*off), 0u);

    settings.shadowsEnabled = true;
    ASSERT_TRUE(resources->apply(settings));
    const auto shadowsRestored = drawAndRead(application, session.scene(), camera, *resources);
    ASSERT_TRUE(shadowsRestored);
    EXPECT_EQ(shadowsRestored->differentPixels(*on), 0u);
    EXPECT_TRUE(shadows->isChecked());
    EXPECT_EQ(document.isDirty(), wasDirty);
}

}  // namespace
}  // namespace sl::editor
