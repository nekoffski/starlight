#include "Workspace.hh"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockSplitter.h>
#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QSplitter>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QtEnvironmentVariables>
#include <QtLogging>
#include <algorithm>
#include <kcore/io/FileSystem.hh>
#include <vector>

#include "EditorTheme.hh"
#include "ModelFixture.hh"
#include "ShaderFixture.hh"
#include "TestAssetRenderer.hh"
#include "panels/InspectorWidget.hh"
#include "panels/ModelPickerDialog.hh"
#include "project/ProjectAssets.hh"
#include "scene/SceneSession.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/scene/RenderRequestBuilder.hh"

namespace sl::editor {
namespace {

constexpr f32 defaultNearPlane = ForwardPointShadowSettings{}.nearPlane;

TEST(WorkspaceLayout, OpensPanelsAroundOneViewport) {
    SceneSession session{defaultNearPlane};
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();

    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    EXPECT_EQ(docks->dockWidgetsMap().size(), 7);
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
    auto* sky = docks->findDockWidget("sky");
    ASSERT_TRUE(sky);
    EXPECT_EQ(sky->dockAreaWidget(), inspector->dockAreaWidget());
    EXPECT_EQ(inspector->dockAreaWidget()->currentDockWidget(), inspector);
    EXPECT_TRUE(panels.actions().contains(sky->toggleViewAction()));
    auto* renderSettings = docks->findDockWidget("render-settings");
    ASSERT_TRUE(renderSettings);
    EXPECT_EQ(renderSettings->dockAreaWidget(), inspector->dockAreaWidget());
    EXPECT_TRUE(panels.actions().contains(renderSettings->toggleViewAction()));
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
    EXPECT_GT(view->width(), workspace.width() * 0.70);

    renderSettings->toggleViewAction()->trigger();
    QApplication::processEvents();
    EXPECT_EQ(inspector->dockAreaWidget()->currentDockWidget(), renderSettings);
    renderSettings->closeDockWidget();
    renderSettings->toggleViewAction()->trigger();
    EXPECT_FALSE(renderSettings->isClosed());
    EXPECT_EQ(inspector->dockAreaWidget()->currentDockWidget(), renderSettings);
}

TEST(WorkspaceLayout, RestoresLayoutWithMissingPanels) {
    SceneSession session{defaultNearPlane};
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
    auto* sky = docks->findDockWidget("sky");
    ASSERT_TRUE(sky);
    docks->removeDockWidget(sky);
    sky->deleteLater();

    auto* renderSettings = docks->findDockWidget("render-settings");
    ASSERT_TRUE(renderSettings);
    docks->removeDockWidget(renderSettings);
    renderSettings->deleteLater();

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
    auto* restoredSky = manager->findDockWidget("sky");
    ASSERT_TRUE(restoredSky);
    restoredSky->toggleView(true);
    QApplication::processEvents();
    EXPECT_TRUE(restoredSky->isVisible());
    restoredSky->toggleView(false);
    restoredSky->toggleView(true);
    QApplication::processEvents();
    EXPECT_TRUE(restoredSky->isVisible());

    auto* restoredSettings = manager->findDockWidget("render-settings");
    ASSERT_TRUE(restoredSettings);
    restoredSettings->toggleView(true);
    QApplication::processEvents();
    EXPECT_TRUE(restoredSettings->isVisible());
}

TEST(WorkspaceLayout, RestoresSplitAndFloatingViewports) {
    SceneSession session{defaultNearPlane};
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
    EXPECT_EQ(resetDocks->dockWidgetsMap().size(), 7);
    EXPECT_TRUE(resetDocks->floatingWidgets().isEmpty());
}

TEST(WorkspaceLayout, RestoresMovedAndClosedRenderSettingsDock) {
    SceneSession session{defaultNearPlane};
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();

    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_TRUE(docks);
    auto* renderSettings = docks->findDockWidget("render-settings");
    ASSERT_TRUE(renderSettings);
    renderSettings->toggleViewAction()->trigger();
    renderSettings->setFloating();
    QApplication::processEvents();
    ASSERT_TRUE(renderSettings->isInFloatingContainer());

    Workspace moved{session, assets, workspace.saveLayout()};
    moved.show();
    QApplication::processEvents();
    auto* restored = moved.findChild<ads::CDockManager*>();
    ASSERT_TRUE(restored);
    auto* panel = restored->findDockWidget("render-settings");
    ASSERT_TRUE(panel);
    EXPECT_TRUE(panel->isInFloatingContainer());
    panel->closeDockWidget();

    Workspace closed{session, assets, moved.saveLayout()};
    auto* closedDocks = closed.findChild<ads::CDockManager*>();
    ASSERT_TRUE(closedDocks);
    auto* closedPanel = closedDocks->findDockWidget("render-settings");
    ASSERT_TRUE(closedPanel);
    EXPECT_TRUE(closedPanel->isClosed());
    closedPanel->toggleViewAction()->trigger();
    EXPECT_FALSE(closedPanel->isClosed());
}

TEST(WorkspaceLayout, ResetsWhenSavedDockStateIsInvalid) {
    SceneSession session{defaultNearPlane};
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
    EXPECT_EQ(docks->dockWidgetsMap().size(), 7);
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
        defaultNearPlane,
        {},
        SceneAssetLoadContext{
            assets,
            [&catalog](const AssetGuid& guid, AssetKind expected) {
                return catalog.resolve(guid, expected);
            },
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
    ASSERT_EQ(components->topLevelItemCount(), 3);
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
    ASSERT_EQ(components->topLevelItemCount(), 3);
    ASSERT_GT(components->topLevelItem(1)->childCount(), 0);
    EXPECT_EQ(
        components->topLevelItem(1)->child(0)->text(1), "Built-in / Sphere"
    );
    workspace.resetLayout();
    EXPECT_EQ(session.selectedEntity(), target);
    EXPECT_EQ(session.modelSource(target), ModelSource{PrimitiveShape::sphere});
}

void pressKey(QWidget* widget, int key) {
    for (auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, key, Qt::NoModifier);
        QApplication::sendEvent(widget, &event);
    }
}

void movePointer(QWidget* field, QEvent::Type type, int offset) {
    QPointF pos(4 + offset, 4);
    QMouseEvent event(
        type, pos, field->mapToGlobal(pos),
        type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
        type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
        Qt::NoModifier
    );
    QApplication::sendEvent(field, &event);
}

TEST(WorkspaceLayout, ReflowsInspectorWithoutReplacingFocusedControls) {
    SceneSession session{defaultNearPlane};
    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    workspace.activateWindow();
    QApplication::processEvents();
    auto* docks = workspace.findChild<ads::CDockManager*>();
    ASSERT_NE(docks, nullptr);
    auto* view = docks->findDockWidget("viewport-1");
    ASSERT_NE(view, nullptr);
    const auto initialWidth = view->width();
    EXPECT_FALSE(workspace.grab().isNull());

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    ASSERT_TRUE(session.addComponent(ComponentKind::directionalLight));
    const auto entity = *session.selectedEntity();
    ASSERT_TRUE(session.setTransform(
        entity, {.position = {-12.345678f, 1.234567e-12f, 12}}
    ));
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_EQ(view->width(), initialWidth);
    auto* x = workspace.findChild<QLineEdit*>("positionX");
    ASSERT_NE(x, nullptr);
    x->setFocus();
    QApplication::processEvents();
    ASSERT_TRUE(x->hasFocus());
    EXPECT_FALSE(workspace.grab().isNull());
    workspace.resize(900, 600);
    QApplication::processEvents();
    EXPECT_TRUE(x->hasFocus());
    EXPECT_EQ(x->text().toFloat(), session.transformValues(entity)->position.x);
    EXPECT_FALSE(workspace.grab().isNull());

    for (const auto* name :
         {"positionY", "positionZ", "positionReset", "rotationX", "rotationY",
          "rotationZ", "rotationReset", "scaleX", "scaleY", "scaleZ",
          "scaleLock", "scaleReset", "pointColor", "pointIntensity",
          "pointRange", "castsShadows", "azimuth", "elevation",
          "directionalIntensity"}) {
        ASSERT_NE(QApplication::focusWidget(), nullptr);
        pressKey(QApplication::focusWidget(), Qt::Key_Tab);
        ASSERT_NE(QApplication::focusWidget(), nullptr);
        EXPECT_EQ(
            QApplication::focusWidget()->objectName(), QString::fromLatin1(name)
        ) << name;
    }

    auto* focused = QApplication::focusWidget();
    auto* viewport =
        workspace.findChild<QTreeWidget*>("sceneComponents")->viewport();
    EXPECT_TRUE(viewport->rect().contains(
        focused->mapTo(viewport, focused->rect().center())
    ));
    auto* dock = docks->findDockWidget("inspector");
    ASSERT_NE(dock, nullptr);
    auto* columns = qobject_cast<QSplitter*>(
        dock->dockAreaWidget()->parentSplitter()->parentWidget()
    );
    ASSERT_NE(columns, nullptr);
    columns->setSizes({540, 360});
    QApplication::processEvents();
    const auto resized = dock->width();
    EXPECT_GT(resized, 300);
    Workspace restored(session, assets, workspace.saveLayout());
    restored.resize(workspace.size());
    restored.show();
    QApplication::processEvents();
    auto* manager = restored.findChild<ads::CDockManager*>();
    ASSERT_NE(manager, nullptr);
    ASSERT_NE(manager->findDockWidget("inspector"), nullptr);
    EXPECT_NEAR(manager->findDockWidget("inspector")->width(), resized, 3);

    InspectorWidget inspector(session, assets);
    inspector.resize(200, 850);
    inspector.show();
    QApplication::processEvents();
    auto* tree = inspector.findChild<QTreeWidget*>("sceneComponents");
    ASSERT_NE(tree, nullptr);
    for (auto* field : inspector.findChildren<QLineEdit*>()) {
        EXPECT_GE(
            field->width(), field->fontMetrics().horizontalAdvance("-12.34")
        );
        EXPECT_LE(
            field->mapTo(tree->viewport(), QPoint{}).x() + field->width(),
            tree->viewport()->width()
        );
    }
    tree->topLevelItem(0)->setExpanded(false);
    auto* range = inspector.findChild<QLineEdit*>("pointRange");
    ASSERT_NE(range, nullptr);
    range->setText("-1");
    pressKey(range, Qt::Key_Return);
    EXPECT_EQ(range->text(), "5");
    EXPECT_FALSE(tree->topLevelItem(0)->isExpanded());
    EXPECT_FALSE(inspector.grab().isNull());
}

TEST(WorkspaceAuthoring, EditsCustomBoundingBoxFieldsAndCancelsDrag) {
    SceneSession session{defaultNearPlane};
    ProjectAssets assets{kc::Path{}};
    ASSERT_TRUE(session.addEntity());
    const auto target = *session.selectedEntity();
    ASSERT_TRUE(session.addComponent(ComponentKind::boundingBox));
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    workspace.activateWindow();
    QApplication::processEvents();

    auto* tree = workspace.findChild<QTreeWidget*>("sceneComponents");
    auto* center = workspace.findChild<QLineEdit*>("boundsCenterX");
    auto* halfExtent = workspace.findChild<QLineEdit*>("boundsHalfExtentY");
    ASSERT_TRUE(tree && center && halfExtent);
    tree->topLevelItem(0)->setExpanded(false);
    const auto bounds = [&] {
        return std::get<CustomBounds>(
            target.get<BoundingBoxComponent>().source
        );
    };
    const auto enter = [](QLineEdit* field, const QString& text) {
        field->setFocus();
        field->setText(text);
        pressKey(field, Qt::Key_Return);
    };

    enter(center, "-1.25");
    EXPECT_FLOAT_EQ(bounds().center.x, -1.25f);
    enter(halfExtent, "2.5");
    EXPECT_FLOAT_EQ(bounds().halfExtents.y, 2.5f);
    enter(halfExtent, "-1");
    EXPECT_EQ(halfExtent->text(), "2.5");
    EXPECT_FLOAT_EQ(bounds().halfExtents.y, 2.5f);

    movePointer(halfExtent, QEvent::MouseButtonPress, 0);
    movePointer(halfExtent, QEvent::MouseMove, -200);
    EXPECT_FLOAT_EQ(bounds().halfExtents.y, 0);
    pressKey(halfExtent, Qt::Key_Escape);
    EXPECT_FLOAT_EQ(bounds().halfExtents.y, 2.5f);
    EXPECT_FLOAT_EQ(bounds().center.x, -1.25f);
}

TEST(WorkspaceAuthoring, EditsLightsAndRestoresPickerAndDragSnapshots) {
    SceneSession session{defaultNearPlane};
    ProjectAssets assets{kc::Path{}};
    ASSERT_TRUE(session.addEntity());
    const auto target = *session.selectedEntity();
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    ASSERT_TRUE(session.addComponent(ComponentKind::directionalLight));
    auto point = target.get<PointLightComponent>();
    point.color = {0.12345678f, 0.5f, 1};
    ASSERT_TRUE(session.setPointLight(target, point));
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    workspace.activateWindow();
    QApplication::processEvents();

    auto* tree = workspace.findChild<QTreeWidget*>("sceneComponents");
    auto* swatch = workspace.findChild<QPushButton*>("pointColor");
    auto* shadows = workspace.findChild<QCheckBox*>("castsShadows");
    auto* range = workspace.findChild<QLineEdit*>("pointRange");
    auto* intensity = workspace.findChild<QLineEdit*>("pointIntensity");
    auto* elevation = workspace.findChild<QLineEdit*>("elevation");
    auto* azimuth = workspace.findChild<QLineEdit*>("azimuth");
    auto* sun = workspace.findChild<QLineEdit*>("directionalIntensity");
    ASSERT_TRUE(
        tree && swatch && shadows && range && intensity && elevation &&
        azimuth && sun
    );
    tree->topLevelItem(0)->setExpanded(false);
    auto enter = [](QLineEdit* field, const QString& text) {
        field->setFocus();
        field->setText(text);
        pressKey(field, Qt::Key_Return);
    };
    enter(range, "0.01");
    pressKey(shadows, Qt::Key_Space);
    EXPECT_FALSE(shadows->isChecked());
    EXPECT_FALSE(target.get<PointLightComponent>().castsShadows);
    enter(range, "6");
    pressKey(shadows, Qt::Key_Space);
    EXPECT_TRUE(target.get<PointLightComponent>().castsShadows);
    enter(range, "0.01");
    EXPECT_EQ(range->text(), "6");
    movePointer(intensity, QEvent::MouseButtonPress, 0);
    movePointer(intensity, QEvent::MouseMove, -100);
    EXPECT_EQ(target.get<PointLightComponent>().intensity, 0);
    pressKey(intensity, Qt::Key_Escape);
    EXPECT_EQ(target.get<PointLightComponent>().intensity, 4);

    enter(azimuth, "450");
    EXPECT_EQ(azimuth->text(), "90");
    enter(elevation, "0");
    enter(sun, "2");
    EXPECT_TRUE(sun->hasFocus());
    EXPECT_FALSE(tree->topLevelItem(0)->isExpanded());
    const auto request =
        RenderRequestBuilder{}.setScene(session.scene()).build();
    ASSERT_TRUE(request);
    ASSERT_EQ(request->scene.pointLights.size(), 1u);
    ASSERT_EQ(request->scene.directionalLights.size(), 1u);
    EXPECT_EQ(request->scene.pointLights.front().range, 6);
    EXPECT_EQ(request->scene.directionalLights.front()->intensity, 2);
    EXPECT_NEAR(
        request->scene.directionalLights.front()->directionTo.x, 1, 1e-6
    );
    const auto source =
        DirectionalLightValues::fromLight({.directionTo = {4, 2, 1}});
    ASSERT_TRUE(session.setDirectionalLight(target, source));
    movePointer(elevation, QEvent::MouseButtonPress, 0);
    movePointer(elevation, QEvent::MouseMove, 200);
    EXPECT_EQ(session.directionalLightValues(target)->elevationDegrees(), 90);
    pressKey(elevation, Qt::Key_Escape);
    EXPECT_EQ(
        session.directionalLightValues(target)->directionTo(),
        source.directionTo()
    );

    auto openPicker = [&] {
        pressKey(swatch, Qt::Key_Space);
        return qobject_cast<QColorDialog*>(QApplication::activeModalWidget());
    };
    const auto rendered = swatch->grab().toImage();
    EXPECT_EQ(rendered.pixelColor(rendered.rect().center()).green(), 188);
    auto* picker = openPicker();
    ASSERT_NE(picker, nullptr);
    EXPECT_EQ(picker->currentColor().green(), 188);
    const auto initial = picker->currentColor();
    picker->setCurrentColor(Qt::yellow);
    picker->setCurrentColor(initial);
    EXPECT_EQ(target.get<PointLightComponent>().color, point.color);
    picker->accept();
    EXPECT_EQ(target.get<PointLightComponent>().color, point.color);
    picker = openPicker();
    ASSERT_NE(picker, nullptr);
    picker->setCurrentColor(QColor(128, 0, 255));
    EXPECT_NEAR(target.get<PointLightComponent>().color.r, 0.21586, 1e-5);
    picker->reject();
    EXPECT_EQ(target.get<PointLightComponent>().color, point.color);
    picker = openPicker();
    ASSERT_NE(picker, nullptr);
    picker->setCurrentColor(Qt::red);
    picker->accept();
    EXPECT_EQ(target.get<PointLightComponent>().color, Vec3f(1, 0, 0));
    QPointer<QColorDialog> pending = openPicker();
    ASSERT_TRUE(pending);
    pending->setCurrentColor(Qt::green);
    ASSERT_TRUE(session.addEntity());
    EXPECT_TRUE(not pending || not pending->isVisible());
    EXPECT_EQ(target.get<PointLightComponent>().color, Vec3f(0, 1, 0));
}

TEST(WorkspaceAuthoring, RetainsPoleAndPreviewAcrossInspectorReconstruction) {
    SceneSession session{defaultNearPlane};
    ProjectAssets assets{kc::Path{}};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::directionalLight));
    const auto entity = *session.selectedEntity();
    Workspace workspace{session, assets, {}};
    workspace.show();
    QApplication::processEvents();
    auto* angle = workspace.findChild<QLineEdit*>("azimuth");
    ASSERT_NE(angle, nullptr);
    angle->setText("120");
    pressKey(angle, Qt::Key_Return);
    ASSERT_TRUE(session.addComponent(ComponentKind::pointLight));
    auto* swatch = workspace.findChild<QPushButton*>("pointColor");
    ASSERT_NE(swatch, nullptr);
    swatch->click();
    QPointer<QColorDialog> dialog =
        qobject_cast<QColorDialog*>(QApplication::activeModalWidget());
    ASSERT_TRUE(dialog);
    dialog->setCurrentColor(Qt::blue);
    workspace.resetLayout();
    QApplication::processEvents();
    EXPECT_FALSE(dialog);
    EXPECT_EQ(entity.get<PointLightComponent>().color, Vec3f(0, 0, 1));
    auto* restored = workspace.findChild<QLineEdit*>("azimuth");
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->text().toFloat(), 120);
}

TEST(WorkspaceAuthoring, ScalesFromGestureStartAndResetsOnlyScale) {
    SceneSession session{defaultNearPlane};
    ProjectAssets assets{kc::Path{}};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const auto target = *session.selectedEntity();
    ASSERT_TRUE(session.setTransform(
        target, {.position = {1, 2, 3}, .scale = {2, 3, 5}}
    ));
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();

    auto* lock = workspace.findChild<QToolButton*>("scaleLock");
    auto* reset = workspace.findChild<QToolButton*>("scaleReset");
    QPointer<QLineEdit> x = workspace.findChild<QLineEdit*>("scaleX");
    ASSERT_TRUE(lock && reset && x);
    EXPECT_FALSE(lock->isChecked());
    pressKey(lock, Qt::Key_Space);
    x->setText("4");
    pressKey(x, Qt::Key_Return);
    EXPECT_EQ(session.transformValues(target)->scale, Vec3f(4, 6, 10));
    const auto matrix = target.get<Transform>().entityToWorld();
    x->setText("3e38");
    pressKey(x, Qt::Key_Return);
    EXPECT_EQ(target.get<Transform>().entityToWorld(), matrix);

    movePointer(x, QEvent::MouseButtonPress, 0);
    movePointer(x, QEvent::MouseMove, -400);
    EXPECT_EQ(target.get<Transform>().entityToWorld(), matrix);
    movePointer(x, QEvent::MouseMove, -600);
    EXPECT_EQ(session.transformValues(target)->scale, Vec3f(-2, -3, -5));
    pressKey(x, Qt::Key_Escape);
    movePointer(x, QEvent::MouseButtonRelease, -600);
    EXPECT_EQ(target.get<Transform>().entityToWorld(), matrix);
    pressKey(reset, Qt::Key_Space);
    EXPECT_TRUE(lock->isChecked());
    EXPECT_EQ(session.transformValues(target)->scale, Vec3f(1));
    EXPECT_EQ(session.transformValues(target)->position, Vec3f(1, 2, 3));

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.selectEntity(target));
    if (x) {
        x->setText("42");
        pressKey(x, Qt::Key_Return);
    }
    EXPECT_EQ(session.transformValues(target)->scale, Vec3f(1));
}

TEST(WorkspaceAuthoring, EditsTransformFieldsAndRejectsInvalidInput) {
    SceneSession session{defaultNearPlane};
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
    const auto matrix = first.get<Transform>().entityToWorld();
    scale->setText("0");
    QApplication::sendEvent(scale, &enter);
    EXPECT_EQ(scale->text(), "-2");
    QApplication::processEvents();
    EXPECT_EQ(first.get<Transform>().entityToWorld(), matrix);
    const auto errors = workspace.findChildren<QLabel*>();
    EXPECT_TRUE(std::ranges::any_of(errors, [](const QLabel* label) {
        return label->isVisible() && label->text().contains("must be nonzero");
    }));
    x->setText("nan");
    QApplication::sendEvent(x, &enter);
    EXPECT_EQ(first.get<Transform>().entityToWorld(), matrix);
    EXPECT_EQ(session.transformValues(first), scaled);

    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    ASSERT_TRUE(session.selectEntity(first));
    workspace.resetLayout();
    QApplication::processEvents();
    auto* restored = workspace.findChild<QLineEdit*>("scaleX");
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->text(), "-2");
    EXPECT_EQ(first.get<Transform>().entityToWorld(), matrix);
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

TEST(WorkspaceAuthoring, DoubleClickRequestsFocusOnlyForPositionedEntities) {
    SceneSession session{defaultNearPlane};
    ASSERT_TRUE(session.addEntity());
    ASSERT_TRUE(session.addComponent(ComponentKind::transform));
    const auto target = *session.selectedEntity();
    const Vec3f position{2, -3, 5};
    ASSERT_TRUE(session.setTransform(target, {.position = position}));
    ASSERT_TRUE(session.addEntity());
    const auto revision = session.revision();

    ProjectAssets assets{kc::Path{}};
    Workspace workspace{session, assets, {}};
    workspace.resize(1200, 760);
    workspace.show();
    QApplication::processEvents();
    auto* outliner = workspace.findChild<QTreeView*>("sceneEntities");
    ASSERT_NE(outliner, nullptr);
    std::vector<Vec3f> requests;
    QObject::connect(
        &session, &SceneSession::focusRequested, &workspace,
        [&](Vec3f point) { requests.push_back(point); }
    );
    const auto click = [&](int row, QEvent::Type type) {
        const auto index = outliner->model()->index(row, 0);
        const QPointF point = outliner->visualRect(index).center();
        auto* view = outliner->viewport();
        QMouseEvent press{
            type,           point,          view->mapToGlobal(point),
            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier
        };
        QApplication::sendEvent(view, &press);
        QMouseEvent release{
            QEvent::MouseButtonRelease,
            point,
            view->mapToGlobal(point),
            Qt::LeftButton,
            Qt::NoButton,
            Qt::NoModifier
        };
        QApplication::sendEvent(view, &release);
    };

    click(0, QEvent::MouseButtonPress);
    EXPECT_EQ(session.selectedEntity(), target);
    EXPECT_TRUE(requests.empty());
    click(0, QEvent::MouseButtonDblClick);
    EXPECT_EQ(requests, std::vector<Vec3f>{position});

    click(1, QEvent::MouseButtonPress);
    click(1, QEvent::MouseButtonDblClick);
    EXPECT_EQ(requests.size(), 1);
    EXPECT_EQ(session.revision(), revision);
}

TEST(WorkspaceAuthoring, EditsTheSelectedEntityAcrossLayoutReset) {
    SceneSession session{defaultNearPlane};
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
    const bool native = qEnvironmentVariableIsSet("SL_EDITOR_TEST_NATIVE");
    if (native) {
        qputenv("QT_QPA_PLATFORM", "cocoa");
    } else {
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    }
    QApplication app(argc, argv);
    sl::editor::applyEditorTheme(app);
    const auto result = RUN_ALL_TESTS();
    if (not GTEST_FLAG_GET(list_tests) &&
        testing::UnitTest::GetInstance()->test_to_run_count() == 0) {
        qCritical("No editor tests matched the test filter");
        return 1;
    }
    return result;
}
