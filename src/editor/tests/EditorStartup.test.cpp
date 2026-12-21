#include <DockManager.h>
#include <DockWidget.h>
#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeView>
#include <QTreeWidget>
#include <kcore/io/FileSystem.hh>
#include <utility>

#include "EditorRenderResources.hh"
#include "EditorSession.hh"
#include "RenderPreferences.hh"
#include "RenderSettings.hh"
#include "SceneDialogFixture.hh"
#include "ShaderFixture.hh"
#include "TestAssetRenderer.hh"
#include "launcher/LauncherDialog.hh"
#include "launcher/RecentProjects.hh"
#include "panels/NumericField.hh"
#include "project/Project.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"

namespace sl::editor {
namespace {

constexpr f32 defaultNearPlane = ForwardPointShadowSettings{}.nearPlane;

Opt<Project> selectRecentProject(RecentProjects& recents) {
    LauncherDialog launcher{recents};
    launcher.show();
    auto* list =
        launcher.findChild<QListWidget*>(QStringLiteral("recentProjects"));
    if (not list || list->count() == 0) {
        return {};
    }
    list->setCurrentRow(0);
    list->setFocus();
    QApplication::processEvents();
    QKeyEvent activate{QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier};
    QApplication::sendEvent(list, &activate);
    return launcher.takeSelectedProject();
}

QWidget* findProjectWindow(const QString& name) {
    for (auto* window : QApplication::topLevelWidgets()) {
        if (window->isVisible() && window->windowTitle().startsWith(name)) {
            return window;
        }
    }
    return nullptr;
}

TEST(EditorStartup, BuildsRenderPathFromShadersAlone) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    Config config;
    config.paths.assets = kc::Path{directory.path().toStdString()};
    for (const Str path :
         {test::testModelShader, "shaders/postprocess/tone_mapping.metallib",
          "shaders/shadow_caster.metallib",
          "shaders/metallic_roughness_shadowed.metallib"}) {
        ASSERT_TRUE(
            test::ShaderFixture::write(
                kc::Path::join(config.paths.assets, path)
            )
        );
    }

    test::TestAssetRenderer renderer;
    AssetSystem assets{config, renderer.proxy()};
    {
        const auto resources = EditorRenderResources::create(
            assets, test::testModelShader, defaultNearPlane
        );
        ASSERT_TRUE(resources) << resources.error().message();
        EXPECT_TRUE(resources->path());
        EXPECT_FALSE(resources->bloomDiagnostic().empty());
        EXPECT_EQ(renderer.samplerCount(), 1u);
        EXPECT_EQ(renderer.shaderCount(), 4u);
        EXPECT_EQ(renderer.primitiveCount(), 1u);
        ASSERT_TRUE(assets.waitForPending());
        EXPECT_EQ(renderer.shaderCount(), 4u);
        EXPECT_EQ(renderer.primitiveCount(), 1u);
    }
    ASSERT_TRUE(assets.waitForPending());
    EXPECT_EQ(renderer.shaderCount(), 0u);
    EXPECT_EQ(renderer.primitiveCount(), 0u);
    EXPECT_EQ(renderer.samplerCount(), 0u);

    renderer.failNextSampler();
    const auto failed = EditorRenderResources::create(
        assets, test::testModelShader, defaultNearPlane
    );
    ASSERT_FALSE(failed);
    EXPECT_EQ(failed.error().code(), ErrorCode::deviceOperationFailed);
    ASSERT_TRUE(assets.waitForPending());
    EXPECT_EQ(renderer.samplerCount(), 0u);
    EXPECT_EQ(renderer.shaderCount(), 0u);
    EXPECT_EQ(renderer.primitiveCount(), 0u);
    const auto missing = EditorRenderResources::create(
        assets, "shaders/missing.metallib", defaultNearPlane
    );
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code(), kc::ErrorCode::fileNotFound);
}

TEST(EditorStartup, RestoresSavedSceneWhenReopeningARecentProject) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto name = QStringLiteral("First Light");
    const auto created = Project::create(directory.path(), name);
    ASSERT_TRUE(created) << created.error().message();
    QSettings settings{
        directory.filePath(QStringLiteral("editor.ini")), QSettings::IniFormat
    };
    RecentProjects recents{settings};
    recents.recordOpened(*created);

    const auto model = kc::Path::join(
        created->rootDirectory().toStdString(), "assets/robot.glb"
    );
    ASSERT_TRUE(kc::FileSystem{}.writeFile(model, "source"));

    {
        auto project = selectRecentProject(recents);
        ASSERT_TRUE(project);
        EditorSession editor{std::move(*project), settings};
        auto* window = findProjectWindow(name);
        ASSERT_NE(window, nullptr);
        if (QApplication::platformName() == "cocoa") {
            ASSERT_NE(
                window->findChild<QWidget*>("perspectiveViewport"), nullptr
            ) << "The native smoke test requires Metal access";
            if (const auto* status = window->findChild<QStatusBar*>()) {
                ASSERT_TRUE(status->currentMessage().isEmpty())
                    << status->currentMessage().toStdString();
            }
        }
        auto* docks = window->findChild<ads::CDockManager*>();
        ASSERT_NE(docks, nullptr);
        auto* assets = docks->findDockWidget("assets");
        ASSERT_NE(assets, nullptr);
        assets->toggleView(true);
        assets->setAsCurrentTab();
        QApplication::processEvents();
        auto* browser = assets->widget()->findChild<QTreeWidget*>("assetTree");
        ASSERT_NE(browser, nullptr);
        ASSERT_EQ(browser->topLevelItem(0)->childCount(), 1);
        EXPECT_EQ(browser->topLevelItem(0)->child(0)->text(0), "robot.glb");
        auto* title = window->findChild<QLabel*>(QStringLiteral("sceneTitle"));
        auto* outliner =
            window->findChild<QTreeView*>(QStringLiteral("sceneEntities"));
        auto* add =
            window->findChild<QPushButton*>(QStringLiteral("addEntity"));
        ASSERT_NE(title, nullptr);
        ASSERT_NE(outliner, nullptr);
        ASSERT_NE(add, nullptr);
        EXPECT_EQ(title->text(), QStringLiteral("Untitled Scene"));
        EXPECT_EQ(outliner->model()->rowCount(), 0);
        EXPECT_TRUE(outliner->selectionModel()->selectedRows().empty());
        auto* heading = window->findChild<QLabel*>("selectedEntityName");
        ASSERT_NE(heading, nullptr);
        EXPECT_EQ(heading->text(), "No entity selected");
        add->click();
        EXPECT_EQ(outliner->model()->rowCount(), 1);
        ASSERT_TRUE(title->text().endsWith("*"));
        auto* save = window->findChild<QAction*>("saveScene");
        ASSERT_NE(save, nullptr);
        {
            test::SceneDialogSequence dialogs{test::SceneDialogSequence::file(
                created->rootDirectory() + "/scenes/start.scene"
            )};
            save->trigger();
        }
        ASSERT_EQ(title->text(), "start.scene");
        auto* newScene = window->findChild<QAction*>("newScene");
        ASSERT_NE(newScene, nullptr);
        newScene->trigger();
        ASSERT_EQ(title->text(), "Untitled Scene");
        ASSERT_EQ(outliner->model()->rowCount(), 0);

        auto* open = window->findChild<QAction*>("openScene");
        ASSERT_NE(open, nullptr);
        {
            test::SceneDialogSequence dialogs{test::SceneDialogSequence::file(
                created->rootDirectory() + "/scenes/start.scene"
            )};
            open->trigger();
        }
        ASSERT_EQ(title->text(), "start.scene");
        ASSERT_EQ(outliner->model()->rowCount(), 1);
        add->click();
        {
            test::SceneDialogSequence dialogs{
                test::SceneDialogSequence::answer(QMessageBox::Discard)
            };
            EXPECT_TRUE(window->close());
        }
    }

    auto project = selectRecentProject(recents);
    ASSERT_TRUE(project);
    EditorSession editor{std::move(*project), settings};
    auto* window = findProjectWindow(name);
    ASSERT_NE(window, nullptr);
    auto* outliner =
        window->findChild<QTreeView*>(QStringLiteral("sceneEntities"));
    ASSERT_NE(outliner, nullptr);
    EXPECT_EQ(outliner->model()->rowCount(), 1);
    auto* title = window->findChild<QLabel*>("sceneTitle");
    ASSERT_NE(title, nullptr);
    EXPECT_EQ(title->text(), "start.scene");
    EXPECT_TRUE(outliner->selectionModel()->selectedRows().empty());
    EXPECT_TRUE(window->close());
}

Result<void> saveActiveLitScene(Project& project) {
    constexpr auto relativePath = "scenes/lit.scene";
    const auto path =
        kc::Path::join(project.rootDirectory().toStdString(), relativePath);
    const Str scene = R"({
    "version": 2,
    "diffuseIrradiance": [
        [0, 0, 0],
        [0, 0, 0],
        [0, 0, 0],
        [0, 0, 0],
        [0, 0, 0],
        [0, 0, 0],
        [0, 0, 0],
        [0, 0, 0],
        [0, 0, 0]
    ],
    "resources": {
        "cube": {
            "kind": "cube",
            "name": "Cube",
            "shader": "shaders/metallic_roughness.metallib",
            "baseColor": [1, 1, 1, 1],
            "emissiveRadiance": [0, 0, 0],
            "metallic": 0,
            "perceptualRoughness": 1
        }
    },
    "entities": [
        {
            "components": {
                "name": "Caster",
                "model": "cube",
                "transform": {
                    "position": [0, 0, 0],
                    "scale": [1, 1, 1],
                    "rotationDegrees": [0, 0, 0]
                }
            }
        },
        {
            "components": {
                "name": "Receiver",
                "model": "cube",
                "transform": {
                    "position": [0, -0.5, 0],
                    "scale": [4, 0.1, 4],
                    "rotationDegrees": [0, 0, 0]
                }
            }
        },
        {
            "components": {
                "name": "Point",
                "pointLight": {
                    "color": [1, 1, 1],
                    "intensity": 8,
                    "range": 5,
                    "castsShadows": true
                },
                "transform": {
                    "position": [1, 1, 1],
                    "scale": [1, 1, 1],
                    "rotationDegrees": [0, 0, 0]
                }
            }
        },
        {
            "components": {
                "name": "Sun",
                "directionalLight": {
                    "directionTo": [0, 1, 0],
                    "intensity": 1,
                    "azimuthDegrees": 0,
                    "elevationDegrees": 90
                }
            }
        }
    ]
})";
    if (const auto written = kc::FileSystem{}.writeFile(path, scene);
        not written) {
        return written;
    }
    return project.setActiveScene(Str{relativePath});
}

void exerciseLiveRenderSettings(
    QWidget& window, ads::CDockManager& docks, ads::CDockWidget& renderDock
) {
    auto* hdr = renderDock.findChild<QCheckBox*>("hdrEnabled");
    auto* shadows = renderDock.findChild<QCheckBox*>("shadowsEnabled");
    auto* directionalResolution =
        renderDock.findChild<QComboBox*>("directionalResolution");
    auto* pointResolution = renderDock.findChild<QComboBox*>("pointResolution");
    auto* view = docks.findDockWidget("viewport-1");
    ASSERT_TRUE(
        hdr && shadows && directionalResolution && pointResolution && view
    );
    ASSERT_GT(directionalResolution->count(), 0);
    ASSERT_GT(pointResolution->count(), 0);

    // Keep the frame timer running while changing settings and resizing or
    // hiding the Perspective. The wait allows a viewport draw between edits.
    constexpr int frameWaitMs = 40;
    for (int i = 0; i < 6; ++i) {
        hdr->click();
        shadows->click();
        if (directionalResolution->isEnabled()) {
            directionalResolution->setCurrentIndex(
                i % directionalResolution->count()
            );
            pointResolution->setCurrentIndex(
                (i + 1) % pointResolution->count()
            );
        }

        view->toggleView(i % 2 == 0);
        window.resize(1000 + 20 * i, 650 + 10 * i);
        QEventLoop frame;
        QTimer::singleShot(frameWaitMs, &frame, &QEventLoop::quit);
        frame.exec();
    }
    view->toggleView(true);
}

TEST(EditorStartup, RetainsRenderSettingsAcrossSceneChangesAndLayoutReset) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    auto project = Project::create(directory.path(), "Render preferences");
    ASSERT_TRUE(project);
    const auto root = project->rootDirectory();
    const bool native = QApplication::platformName() == "cocoa";
    if (native) {
        ASSERT_TRUE(saveActiveLitScene(*project));
    }

    QSettings storage{directory.filePath("render.ini"), QSettings::IniFormat};
    RenderPreferences preferences{storage, root};
    RenderSettings expected{
        .hdrEnabled = false,
        .exposure = 1.5f,
        .bloomEnabled = true,
        .shadowsEnabled = false
    };
    preferences.save(expected);
    {
        EditorSession editor{std::move(*project), storage};
        auto* window = findProjectWindow("Render preferences");
        ASSERT_TRUE(window);
        auto* dockManager = window->findChild<ads::CDockManager*>();
        ASSERT_TRUE(dockManager);
        auto* renderDock = dockManager->findDockWidget("render-settings");
        ASSERT_TRUE(renderDock);
        renderDock->toggleView(true);
        renderDock->setAsCurrentTab();
        QApplication::processEvents();

        auto* hdr = renderDock->findChild<QCheckBox*>("hdrEnabled");
        auto* exposure = renderDock->findChild<NumericField*>("exposure");
        auto* bloom = renderDock->findChild<QCheckBox*>("bloomEnabled");
        auto* shadows = renderDock->findChild<QCheckBox*>("shadowsEnabled");
        ASSERT_TRUE(hdr && exposure && bloom && shadows);
        if (native) {
            ASSERT_TRUE(hdr->isEnabled());
            EXPECT_FALSE(hdr->isChecked());
            EXPECT_EQ(exposure->text().toFloat(), expected.exposure);
            EXPECT_TRUE(bloom->isChecked());
            EXPECT_FALSE(bloom->isEnabled());
            EXPECT_FALSE(shadows->isChecked());
            ASSERT_NO_FATAL_FAILURE(
                exerciseLiveRenderSettings(*window, *dockManager, *renderDock)
            );
            expected = preferences.load();
        } else {
            EXPECT_FALSE(hdr->isEnabled());
        }

        auto* title = window->findChild<QLabel*>("sceneTitle");
        ASSERT_TRUE(title);
        EXPECT_EQ(title->text(), native ? "lit.scene" : "Untitled Scene");
        auto* newScene = window->findChild<QAction*>("newScene");
        ASSERT_TRUE(newScene);
        if (native) {
            newScene->trigger();
            EXPECT_EQ(title->text(), "Untitled Scene");
        }

        auto* save = window->findChild<QAction*>("saveScene");
        ASSERT_TRUE(save);
        {
            test::SceneDialogSequence dialogs{
                test::SceneDialogSequence::file(root + "/scenes/test.scene")
            };
            save->trigger();
        }
        EXPECT_EQ(title->text(), "test.scene");

        newScene->trigger();
        EXPECT_EQ(title->text(), "Untitled Scene");
        EXPECT_EQ(preferences.load(), expected);

        auto* reset = window->findChild<QPushButton*>("resetWorkspace");
        ASSERT_TRUE(reset);
        reset->click();
        QApplication::processEvents();
        dockManager = window->findChild<ads::CDockManager*>();
        ASSERT_TRUE(dockManager);
        renderDock = dockManager->findDockWidget("render-settings");
        ASSERT_TRUE(renderDock);
        renderDock->toggleView(true);
        renderDock->setAsCurrentTab();
        EXPECT_EQ(preferences.load(), expected);
        if (native) {
            const auto* resetHdr =
                renderDock->findChild<QCheckBox*>("hdrEnabled");
            ASSERT_TRUE(resetHdr);
            EXPECT_EQ(resetHdr->isChecked(), expected.hdrEnabled);
        }
        EXPECT_TRUE(window->close());
    }

    auto reopened = Project::open(root);
    ASSERT_TRUE(reopened);
    EditorSession editor{std::move(*reopened), storage};
    auto* window = findProjectWindow("Render preferences");
    ASSERT_TRUE(window);
    auto* dockManager = window->findChild<ads::CDockManager*>();
    ASSERT_TRUE(dockManager);
    auto* renderDock = dockManager->findDockWidget("render-settings");
    ASSERT_TRUE(renderDock);
    EXPECT_FALSE(renderDock->isClosed());
    EXPECT_EQ(preferences.load(), expected);
    if (native) {
        const auto* hdr = renderDock->findChild<QCheckBox*>("hdrEnabled");
        const auto* exposure = renderDock->findChild<NumericField*>("exposure");
        ASSERT_TRUE(hdr && exposure);
        EXPECT_EQ(hdr->isChecked(), expected.hdrEnabled);
        EXPECT_EQ(exposure->text().toFloat(), expected.exposure);
    }
    EXPECT_TRUE(window->close());
}

TEST(
    EditorStartup, ReportsInvalidRecordedSceneWithoutClearingPreferenceOnClose
) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    auto project = Project::create(directory.path(), "Missing Scene");
    ASSERT_TRUE(project);
    ASSERT_TRUE(project->setActiveScene(Str{"scenes/missing.scene"}));
    const auto root = project->rootDirectory();
    QSettings settings{directory.filePath("editor.ini"), QSettings::IniFormat};
    {
        EditorSession editor{std::move(*project), settings};
        auto* window = findProjectWindow("Missing Scene");
        ASSERT_NE(window, nullptr);
        auto* title = window->findChild<QLabel*>("sceneTitle");
        ASSERT_NE(title, nullptr);
        EXPECT_EQ(title->text(), "Untitled Scene");
        auto* status = window->findChild<QStatusBar*>();
        ASSERT_NE(status, nullptr);
        EXPECT_TRUE(status->currentMessage().contains("missing.scene"));
        EXPECT_TRUE(window->close());
    }
    const auto reopened = Project::open(root);
    ASSERT_TRUE(reopened);
    EXPECT_EQ(reopened->settings().activeScene, "scenes/missing.scene");
}

TEST(EditorStartup, ReportsMalformedOptionalPreferenceWithoutRepairingOnClose) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto created =
        Project::create(directory.path(), "Malformed Settings");
    ASSERT_TRUE(created);
    const auto metadata = kc::Path::join(
        created->rootDirectory().toStdString(), "project.starlight"
    );
    const kc::FileSystem fs;
    const Str bytes =
        R"({"version":1,"name":"Malformed Settings","settings":{"activeScene":42,"other":"keep"}})";
    ASSERT_TRUE(fs.writeFile(metadata, bytes));
    auto project = Project::open(created->rootDirectory());
    ASSERT_TRUE(project);
    QSettings settings{directory.filePath("editor.ini"), QSettings::IniFormat};
    EditorSession editor{std::move(*project), settings};
    auto* window = findProjectWindow("Malformed Settings");
    ASSERT_NE(window, nullptr);
    auto* title = window->findChild<QLabel*>("sceneTitle");
    ASSERT_NE(title, nullptr);
    EXPECT_EQ(title->text(), "Untitled Scene");
    auto* status = window->findChild<QStatusBar*>();
    ASSERT_NE(status, nullptr);
    EXPECT_TRUE(status->currentMessage().contains("activeScene"));
    EXPECT_TRUE(window->close());
    EXPECT_EQ(fs.readFile(metadata), bytes);
}

}  // namespace
}  // namespace sl::editor
