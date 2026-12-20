#include <DockManager.h>
#include <DockWidget.h>
#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTreeView>
#include <QTreeWidget>
#include <kcore/io/FileSystem.hh>
#include <utility>

#include "EditorSession.hh"
#include "SceneDialogFixture.hh"
#include "ShaderFixture.hh"
#include "TestAssetRenderer.hh"
#include "launcher/LauncherDialog.hh"
#include "launcher/RecentProjects.hh"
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
