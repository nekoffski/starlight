#include "Workspace.hh"

#include <DockManager.h>
#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <algorithm>
#include <kcore/io/FileSystem.hh>

#include "EditorTheme.hh"
#include "ModelFixture.hh"
#include "ShaderFixture.hh"
#include "TestAssetRenderer.hh"
#include "panels/ModelPickerDialog.hh"
#include "project/ProjectAssets.hh"
#include "scene/SceneSession.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/scene/RenderRequestBuilder.hh"

namespace sl::editor {
namespace {

TEST(WorkspaceLayout, OpensPanelsAroundOneViewport) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();

    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    EXPECT_EQ(docks->dockWidgetsMap().size(), 5);
    auto* outliner = docks->findDockWidget(QStringLiteral("outliner"));
    auto* inspector = docks->findDockWidget(QStringLiteral("inspector"));
    auto* console = docks->findDockWidget(QStringLiteral("console"));
    auto* view = docks->findDockWidget(QStringLiteral("viewport-1"));
    ASSERT_NE(outliner, nullptr);
    ASSERT_NE(inspector, nullptr);
    ASSERT_NE(console, nullptr);
    auto* browser = docks->findDockWidget(QStringLiteral("assets"));
    ASSERT_NE(browser, nullptr);
    EXPECT_EQ(browser->dockAreaWidget(), console->dockAreaWidget());
    QMenu panels;
    workspace.addPanelActions(panels);
    EXPECT_TRUE(panels.actions().contains(browser->toggleViewAction()));
    ASSERT_NE(view, nullptr);

    EXPECT_LT(
        view->mapTo(&workspace, QPoint{}).x(),
        outliner->mapTo(&workspace, QPoint{}).x()
    );
    EXPECT_LT(
        outliner->mapTo(&workspace, QPoint{}).y(),
        inspector->mapTo(&workspace, QPoint{}).y()
    );
    EXPECT_LT(
        view->mapTo(&workspace, QPoint{}).x(),
        inspector->mapTo(&workspace, QPoint{}).x()
    );
    EXPECT_LT(
        view->mapTo(&workspace, QPoint{}).y(),
        browser->mapTo(&workspace, QPoint{}).y()
    );
    EXPECT_GT(view->width(), outliner->width());
    EXPECT_GT(view->width(), inspector->width());
    EXPECT_GT(view->height(), browser->height());
}

TEST(WorkspaceLayout, RestoresLayoutSavedWithoutAssetsPanel) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace previous{session, assets, {}};
    previous.resize(1200, 760);
    previous.show();
    previous.addViewport();
    QApplication::processEvents();
    auto* docks = previous.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    auto* browser = docks->findDockWidget("assets");
    ASSERT_NE(browser, nullptr);
    docks->removeDockWidget(browser);
    browser->deleteLater();
    Workspace restored{session, assets, previous.saveLayout()};
    restored.resize(900, 600);
    restored.show();
    QApplication::processEvents();
    auto* manager = restored.findChild<ads::CDockManager*>();
    ASSERT_NE(manager, nullptr);
    EXPECT_NE(manager->findDockWidget("viewport-2"), nullptr);
    auto* panel = manager->findDockWidget("assets");
    ASSERT_NE(panel, nullptr);
    panel->toggleView(true);
    QApplication::processEvents();
    EXPECT_TRUE(panel->isVisible());
}

TEST(WorkspaceLayout, RestoresSplitAndFloatingViewports) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();
    workspace.addViewport();
    workspace.addViewport();
    QApplication::processEvents();

    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    auto* third = docks->findDockWidget(QStringLiteral("viewport-3"));
    ASSERT_NE(third, nullptr);
    third->setFloating();
    QApplication::processEvents();
    ASSERT_TRUE(third->isInFloatingContainer());

    Workspace restored{session, assets, workspace.saveLayout()};
    restored.resize(1200, 760);
    restored.show();
    QApplication::processEvents();

    auto* restoredDocks = restored.findChild<ads::CDockManager*>();
    ASSERT_NE(restoredDocks, nullptr);
    auto* first = restoredDocks->findDockWidget(QStringLiteral("viewport-1"));
    auto* second = restoredDocks->findDockWidget(QStringLiteral("viewport-2"));
    auto* floating =
        restoredDocks->findDockWidget(QStringLiteral("viewport-3"));
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    ASSERT_NE(floating, nullptr);
    EXPECT_TRUE(floating->isInFloatingContainer());
    EXPECT_NE(first->dockAreaWidget(), second->dockAreaWidget());
    EXPECT_LT(
        first->mapTo(&restored, QPoint{}).x(),
        second->mapTo(&restored, QPoint{}).x()
    );

    second->closeDockWidget();
    EXPECT_EQ(
        restoredDocks->findDockWidget(QStringLiteral("viewport-2")), nullptr
    );
    restored.resetLayout();
    auto* resetDocks = restored.findChild<ads::CDockManager*>();
    ASSERT_NE(resetDocks, nullptr);
    EXPECT_EQ(resetDocks->dockWidgetsMap().size(), 5);
    EXPECT_TRUE(resetDocks->floatingWidgets().isEmpty());
}

TEST(WorkspaceLayout, ResetsWhenSavedDockStateIsInvalid) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{
        session,
        assets,
        {
            {QStringLiteral("dockState"), QByteArray{"invalid state"}},
            {QStringLiteral("viewports"),
             QStringList{QStringLiteral("viewport-2")}},
        }
    };
    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    EXPECT_EQ(docks->dockWidgetsMap().size(), 5);
    EXPECT_EQ(docks->findDockWidget(QStringLiteral("viewport-2")), nullptr);
}

TEST(
    WorkspaceAuthoring,
    ModelPickerKeepsControlsVisibleWithLongNamesAndNarrowSize
) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const kc::Path root{directory.path().toStdString()};
    const auto name = Str(85, 'x') + "-model.glb";
    ASSERT_TRUE(
        kc::FileSystem{}.writeFile(kc::Path::join(root, name), "source")
    );
    ProjectAssets catalog{root};
    catalog.refresh();
    const auto model = catalog.findByPath(name);
    ASSERT_TRUE(model);
    ModelPickerDialog picker{catalog, ModelSource{model->guid}};
    picker.resize(285, 265);
    picker.show();
    QApplication::processEvents();
    auto* tree = picker.findChild<QTreeWidget*>("modelChoices");
    auto* actions = picker.findChild<QDialogButtonBox*>("modelPickerActions");
    ASSERT_TRUE(tree && actions);
    ASSERT_EQ(tree->topLevelItemCount(), 2);
    ASSERT_GT(tree->topLevelItem(1)->childCount(), 0);
    auto* row = tree->topLevelItem(1)->child(0);
    EXPECT_EQ(picker.selectedSource(), ModelSource{model->guid});
    EXPECT_EQ(row->toolTip(0), QString::fromStdString(name));
    EXPECT_TRUE(tree->viewport()->rect().contains(tree->visualItemRect(row)));
    for (auto* button : actions->buttons()) {
        EXPECT_TRUE(picker.rect().contains(
            QRect{button->mapTo(&picker, QPoint{}), button->size()}
        ));
    }
    EXPECT_FALSE(picker.grab().isNull());
    tree->setCurrentItem(tree->topLevelItem(1));
    EXPECT_FALSE(actions->button(QDialogButtonBox::Ok)->isEnabled());
    QKeyEvent escape{QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier};
    QApplication::sendEvent(&picker, &escape);
    EXPECT_EQ(picker.result(), QDialog::Rejected);
}

TEST(WorkspaceAuthoring, PicksModelsAndObservesCatalogChanges) {
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const kc::Path root{directory.path().toStdString()};
    Config config;
    config.paths.assets = root;
    const kc::FileSystem files;
    const auto shader = kc::Path::join(root, test::testModelShader);
    ASSERT_TRUE(test::ShaderFixture::write(shader));
    const auto projectRoot = kc::Path::join(root, "project");
    ASSERT_TRUE(files.createDirectory(projectRoot));
    const auto projectModel = kc::Path::join(projectRoot, "Cube.glb");
    ASSERT_TRUE(test::ModelFixture::write(projectModel));
    ProjectAssets catalog{projectRoot};
    catalog.refresh();
    const auto entry = catalog.findByPath("Cube.glb");
    ASSERT_TRUE(entry);
    test::TestAssetRenderer renderer;
    AssetSystem assets{config, renderer.proxy()};
    SceneSession session{
        {},
        SceneModelLoading{
            assets,
            [&catalog](const AssetGuid& guid) { return catalog.resolve(guid); },
            test::testModelShader
        }
    };
    Workspace workspace{session, catalog, {}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();
    auto* addEntity = workspace.findChild<QPushButton*>("addEntity");
    ASSERT_NE(addEntity, nullptr);
    addEntity->click();
    ASSERT_TRUE(session.selectedEntity());
    const auto target = *session.selectedEntity();
    auto* outliner = workspace.findChild<QTreeView*>("sceneEntities");
    ASSERT_NE(outliner, nullptr);
    const auto originalIcon = outliner->model()
                                  ->index(0, 0)
                                  .data(Qt::DecorationRole)
                                  .value<QIcon>()
                                  .pixmap(16, 16)
                                  .toImage();
    auto* addComponent = workspace.findChild<QToolButton*>("addComponent");
    ASSERT_NE(addComponent, nullptr);
    const auto actions = addComponent->menu()->actions();
    const auto modelAction =
        std::ranges::find_if(actions, [](const QAction* action) {
            return action->text() == QStringLiteral("Model…");
        });
    ASSERT_NE(modelAction, actions.end());
    ASSERT_TRUE((*modelAction)->isEnabled());

    QTimer::singleShot(0, &workspace, [] {
        auto* dialog =
            qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        dialog->reject();
    });
    (*modelAction)->trigger();
    EXPECT_FALSE(target.read<ModelComponent>());

    const auto selectProject = [&] {
        auto* dialog =
            qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        const auto closeDialog = qScopeGuard([dialog] {
            if (dialog->isVisible()) {
                dialog->reject();
            }
        });
        auto* choices = dialog->findChild<QTreeWidget*>("modelChoices");
        ASSERT_NE(choices, nullptr);
        ASSERT_EQ(choices->topLevelItemCount(), 2);
        ASSERT_GT(choices->topLevelItem(0)->childCount(), 0);
        ASSERT_GT(choices->topLevelItem(1)->childCount(), 0);
        EXPECT_EQ(choices->topLevelItem(0)->child(0)->text(0), "Cube");
        EXPECT_EQ(choices->topLevelItem(1)->child(0)->text(0), "Cube.glb");
        choices->setCurrentItem(choices->topLevelItem(1)->child(0));
        QKeyEvent key{QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier};
        QApplication::sendEvent(choices, &key);
    };
    QTimer::singleShot(0, &workspace, selectProject);
    (*modelAction)->trigger();
    ASSERT_EQ(session.modelSource(target), ModelSource{entry->guid});
    const auto attachedIcon = outliner->model()
                                  ->index(0, 0)
                                  .data(Qt::DecorationRole)
                                  .value<QIcon>()
                                  .pixmap(16, 16)
                                  .toImage();
    EXPECT_NE(attachedIcon, originalIcon);
    EXPECT_FALSE(outliner->selectionModel()->selectedRows().empty());
    EXPECT_FALSE((*modelAction)->isEnabled());
    auto* components = workspace.findChild<QTreeWidget*>("sceneComponents");
    ASSERT_NE(components, nullptr);
    ASSERT_EQ(components->topLevelItemCount(), 2);
    ASSERT_GT(components->topLevelItem(1)->childCount(), 0);
    const auto* sourceRow = components->topLevelItem(1)->child(0);
    EXPECT_EQ(sourceRow->text(1), "Cube.glb");
    const auto longName = Str(65, 'x') + "-renamed.glb";
    const auto renamed = kc::Path::join(projectRoot, longName);
    ASSERT_TRUE(files.rename(projectModel, renamed));
    ASSERT_TRUE(files.rename(projectModel + ".meta", renamed + ".meta"));
    catalog.refresh();
    EXPECT_EQ(sourceRow->text(1), QString::fromStdString(longName));
    EXPECT_EQ(sourceRow->toolTip(1), QString::fromStdString(longName));
    QApplication::processEvents();

    // Commit Transform edits through the themed Inspector before replacement.
    ASSERT_TRUE(target.read<ModelComponent>());
    ASSERT_GT(target.get<ModelComponent>().model->nodes().size(), 1u);
    const auto nodeTransform =
        target.get<ModelComponent>().model->nodes()[1].localToParent;
    const auto edit = [&](const char* name, const QString& value) {
        auto* field = workspace.findChild<QLineEdit*>(name);
        ASSERT_NE(field, nullptr);
        field->setFocus();
        field->setText(value);
        QKeyEvent key{QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier};
        QApplication::sendEvent(field, &key);
    };
    edit("positionX", "0.25");
    edit("rotationZ", "35");
    edit("scaleY", "1.5");
    const auto edited = session.transformValues(target);
    ASSERT_TRUE(edited);
    EXPECT_FLOAT_EQ(edited->position.x, 0.25f);
    EXPECT_FLOAT_EQ(edited->rotationDegrees.z, 35.0f);
    EXPECT_FLOAT_EQ(edited->scale.y, 1.5f);
    EXPECT_EQ(
        target.get<ModelComponent>().model->nodes()[1].localToParent,
        nodeTransform
    );
    const auto request =
        RenderRequestBuilder{}.setScene(session.scene()).build();
    ASSERT_TRUE(request);
    EXPECT_FALSE(request->scene.drawGroups.empty());

    auto* change = workspace.findChild<QPushButton*>("changeModel");
    ASSERT_NE(change, nullptr);
    QTimer::singleShot(0, &workspace, [] {
        auto* dialog =
            qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        const auto closeDialog = qScopeGuard([dialog] {
            if (dialog->isVisible()) {
                dialog->reject();
            }
        });
        auto* choices = dialog->findChild<QTreeWidget*>("modelChoices");
        ASSERT_NE(choices, nullptr);
        ASSERT_GT(choices->topLevelItemCount(), 0);
        ASSERT_GT(choices->topLevelItem(0)->childCount(), 1);
        choices->setCurrentItem(choices->topLevelItem(0)->child(1));
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        ASSERT_NE(buttons, nullptr);
        auto* choose = buttons->button(QDialogButtonBox::Ok);
        ASSERT_NE(choose, nullptr);
        choose->click();
    });
    change->click();
    EXPECT_EQ(session.modelSource(target), ModelSource{PrimitiveShape::sphere});
    EXPECT_EQ(session.transformValues(target), edited);
    EXPECT_EQ(session.selectedEntity(), target);
    ASSERT_EQ(components->topLevelItemCount(), 2);
    ASSERT_GT(components->topLevelItem(1)->childCount(), 0);
    EXPECT_EQ(
        components->topLevelItem(1)->child(0)->text(1), "Built-in / Sphere"
    );
    workspace.resetLayout();
    EXPECT_EQ(session.selectedEntity(), target);
    EXPECT_EQ(session.modelSource(target), ModelSource{PrimitiveShape::sphere});
}

TEST(WorkspaceAuthoring, EditsTransformFieldsAndRejectsInvalidInput) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    workspace.resize(900, 600);
    workspace.show();
    QApplication::processEvents();
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    ASSERT_TRUE(session.selectedEntity());
    const auto first = *session.selectedEntity();
    auto* componentMenu = workspace.findChild<QToolButton*>("addComponent");
    ASSERT_NE(componentMenu, nullptr);
    const auto available = componentMenu->menu()->actions();
    const auto disabledModel =
        std::ranges::find_if(available, [](const QAction* action) {
            return action->text().startsWith("Model");
        });
    ASSERT_NE(disabledModel, available.end());
    EXPECT_FALSE((*disabledModel)->isEnabled());
    EXPECT_TRUE(
        (*disabledModel)->text().contains("Rendering backend unavailable")
    );
    auto* x = workspace.findChild<QLineEdit*>("positionX");
    auto* y = workspace.findChild<QLineEdit*>("positionY");
    auto* scale = workspace.findChild<QLineEdit*>("scaleX");
    ASSERT_TRUE(x && y && scale);
    workspace.activateWindow();
    QApplication::processEvents();
    x->setFocus();
    QApplication::processEvents();
    ASSERT_EQ(QApplication::focusWidget(), x);
    x->selectAll();
    QKeyEvent type{
        QEvent::KeyPress, Qt::Key_1, Qt::NoModifier, QStringLiteral("1.234567")
    };
    QApplication::sendEvent(x, &type);
    ASSERT_EQ(x->text(), "1.234567");
    QKeyEvent tab{QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier};
    QApplication::sendEvent(x, &tab);
    QApplication::processEvents();
    EXPECT_EQ(QApplication::focusWidget(), y)
        << (QApplication::focusWidget()
                ? QApplication::focusWidget()->objectName().toStdString()
                : "no focus");
    const auto located = session.transformValues(first);
    ASSERT_TRUE(located);
    EXPECT_FLOAT_EQ(located->position.x, 1.234567f);
    QKeyEvent enter{QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier};
    scale->setFocus();
    scale->setText("-2");
    QApplication::sendEvent(scale, &enter);
    const auto scaled = session.transformValues(first);
    ASSERT_TRUE(scaled);
    EXPECT_FLOAT_EQ(scaled->scale.x, -2.0f);
    const auto matrix = first.get<Transform>().entityToWorld;
    scale->setText("0");
    QApplication::sendEvent(scale, &enter);
    EXPECT_EQ(scale->text(), "-2");
    QApplication::processEvents();
    EXPECT_EQ(first.get<Transform>().entityToWorld, matrix);
    const auto errors = workspace.findChildren<QLabel*>();
    EXPECT_TRUE(std::ranges::any_of(errors, [](const QLabel* label) {
        return label->isVisible() && label->text().contains("must be nonzero");
    }));
    x->setText("nan");
    QApplication::sendEvent(x, &enter);
    EXPECT_EQ(first.get<Transform>().entityToWorld, matrix);
    EXPECT_EQ(session.transformValues(first), scaled);

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    ASSERT_TRUE(session.selectEntity(first));
    workspace.resetLayout();
    QApplication::processEvents();
    auto* restored = workspace.findChild<QLineEdit*>("scaleX");
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->text(), "-2");
    EXPECT_EQ(first.get<Transform>().entityToWorld, matrix);
    EXPECT_FALSE(workspace.grab().isNull());
    auto* components = workspace.findChild<QTreeWidget*>("sceneComponents");
    ASSERT_NE(components, nullptr);
    EXPECT_GT(restored->width(), 20);
    EXPECT_TRUE(components->viewport()->rect().contains(
        QRect{
            restored->mapTo(components->viewport(), QPoint{}), restored->size()
        }
    ));
}

TEST(WorkspaceAuthoring, EditsTheSelectedEntityAcrossLayoutReset) {
    SceneSession session;
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    auto* create =
        workspace.findChild<QPushButton*>(QStringLiteral("addEntity"));
    ASSERT_NE(create, nullptr);
    create->click();
    const auto first = session.selectedEntity();
    ASSERT_TRUE(first);
    create->click();
    ASSERT_EQ(session.entities().size(), 2);
    ASSERT_NE(session.selectedEntity(), first);

    auto* outliner =
        workspace.findChild<QTreeView*>(QStringLiteral("sceneEntities"));
    ASSERT_NE(outliner, nullptr);
    outliner->selectionModel()->select(
        outliner->model()->index(0, 0), QItemSelectionModel::ClearAndSelect
    );
    EXPECT_EQ(session.selectedEntity(), first);
    auto* add =
        workspace.findChild<QToolButton*>(QStringLiteral("addComponent"));
    ASSERT_NE(add, nullptr);
    const auto actions = add->menu()->actions();
    const auto pointAction =
        std::ranges::find_if(actions, [](const QAction* action) {
            return action->text() == QStringLiteral("Point Light");
        });
    ASSERT_NE(pointAction, actions.end());
    auto* point = *pointAction;
    ASSERT_TRUE(point->isEnabled());
    point->trigger();
    EXPECT_FALSE(point->isEnabled());
    EXPECT_TRUE(first->read<PointLightComponent>());
    EXPECT_FALSE(session.entities().back().read<PointLightComponent>());

    workspace.resetLayout();
    EXPECT_EQ(session.selectedEntity(), first);
    auto* components =
        workspace.findChild<QTreeWidget*>(QStringLiteral("sceneComponents"));
    ASSERT_NE(components, nullptr);
    ASSERT_EQ(components->topLevelItemCount(), 2);
    EXPECT_EQ(
        components->topLevelItem(1)->text(0), QStringLiteral("Point Light")
    );
    outliner = workspace.findChild<QTreeView*>(QStringLiteral("sceneEntities"));
    ASSERT_NE(outliner, nullptr);
    outliner->selectionModel()->clearSelection();
    EXPECT_FALSE(session.selectedEntity());
    add = workspace.findChild<QToolButton*>(QStringLiteral("addComponent"));
    ASSERT_NE(add, nullptr);
    EXPECT_FALSE(add->isEnabled());
}

}  // namespace
}  // namespace sl::editor

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    sl::editor::applyEditorTheme(app);
    return RUN_ALL_TESTS();
}
