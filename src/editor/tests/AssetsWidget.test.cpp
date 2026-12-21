#include "panels/AssetsWidget.hh"

#include <gtest/gtest.h>

#include <QApplication>
#include <QFileDialog>
#include <QKeyEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <kcore/Random.hh>
#include <kcore/io/FileSystem.hh>

#include "project/ProjectAssets.hh"

namespace sl::editor {
namespace {

class AssetsWidgetTest : public testing::Test {
   protected:
    const kc::FileSystem files;
    const kc::Path root =
        kc::Path::join(kc::Path::cwd(), kc::RandomEngine::get().uuid());

    void SetUp() override { ASSERT_TRUE(files.createDirectory(root)); }
    void TearDown() override { EXPECT_TRUE(files.removeAll(root)); }
};

void press(QWidget& control, Qt::Key key) {
    control.setFocus();
    for (auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, key, Qt::NoModifier);
        QApplication::sendEvent(&control, &event);
    }
    QApplication::processEvents();
}

TEST_F(AssetsWidgetTest, RefreshFollowsSelectionAndDisplaysRecoverableErrors) {
    ProjectAssets assets{root};
    assets.refresh();
    AssetsWidget panel{assets};
    panel.resize(900, 170);
    panel.show();
    QApplication::processEvents();

    auto* tree = panel.findChild<QTreeWidget*>();
    auto* refresh = panel.findChild<QPushButton*>("refreshAssets");
    auto* errors = panel.findChild<QPlainTextEdit*>();
    ASSERT_TRUE(tree && refresh && errors);
    ASSERT_EQ(tree->topLevelItemCount(), 2);
    ASSERT_EQ(tree->topLevelItem(0)->childCount(), 0);
    ASSERT_EQ(tree->topLevelItem(1)->text(0), "Built-in");
    ASSERT_EQ(tree->topLevelItem(1)->childCount(), 2);
    EXPECT_FALSE(errors->isVisible());

    const Str name = Str(90, 'x') + "-house.glb";
    ASSERT_TRUE(files.writeFile(kc::Path::join(root, name), "source"));
    assets.refresh();
    press(*tree, Qt::Key_Down);
    ASSERT_NE(tree->currentItem(), nullptr);
    ASSERT_EQ(tree->currentItem()->text(0), QString::fromStdString(name));
    EXPECT_EQ(
        tree->currentItem()->toolTip(0),
        QString::fromStdString("assets/" + name)
    );

    panel.resize(270, 165);
    QApplication::processEvents();
    EXPECT_TRUE(panel.rect().contains(refresh->geometry()));

    const auto oldPath = kc::Path::join(root, name);
    ASSERT_TRUE(files.createDirectory(kc::Path::join(root, "vehicles")));
    const auto newPath = kc::Path::join(root, "vehicles/car.glb");
    ASSERT_TRUE(files.rename(oldPath, newPath));
    ASSERT_TRUE(files.rename(oldPath + ".meta", newPath + ".meta"));
    const auto bad = kc::Path::join(root, "bad.glb");
    ASSERT_TRUE(files.writeFile(bad, "source"));
    ASSERT_TRUE(files.writeFile(bad + ".meta", "bad"));
    press(*refresh, Qt::Key_Space);
    EXPECT_EQ(tree->currentItem()->text(0), "car.glb");
    EXPECT_EQ(tree->currentItem()->parent()->text(0), "vehicles");
    EXPECT_TRUE(tree->currentItem()->parent()->isExpanded());
    EXPECT_TRUE(errors->isVisible());
    EXPECT_TRUE(errors->toPlainText().contains("bad.glb.meta"));

    ASSERT_TRUE(files.remove(bad + ".meta"));
    press(*refresh, Qt::Key_Space);
    EXPECT_FALSE(errors->isVisible());
    EXPECT_FALSE(panel.grab().isNull());
}

TEST_F(AssetsWidgetTest, ImportsIntoSelectedFolderAndHonorsCancellation) {
    ASSERT_TRUE(files.createDirectory(kc::Path::join(root, "assets/props")));
    ASSERT_TRUE(files.writeFile(
        kc::Path::join(root, "chair.gltf"), R"({"asset":{"version":"2.0"}})"
    ));

    ProjectAssets assets{kc::Path::join(root, "assets")};
    assets.refresh();
    AssetsWidget panel{assets};
    panel.show();

    auto* tree = panel.findChild<QTreeWidget*>();
    auto* add = panel.findChild<QPushButton*>("importAsset");
    ASSERT_TRUE(tree && add);
    press(*tree, Qt::Key_Down);
    ASSERT_EQ(tree->currentItem()->text(0), "props");

    for (bool cancel : {true, false}) {
        QTimer::singleShot(0, &panel, [&] {
            auto* dialog =
                qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            ASSERT_NE(dialog, nullptr);
            if (cancel) {
                dialog->reject();
                return;
            }
            dialog->selectFile(
                QString::fromStdString(kc::Path::join(root, "chair.gltf").str())
            );
            static_cast<QDialog*>(dialog)->accept();
        });
        press(*add, Qt::Key_Space);
        if (cancel) {
            EXPECT_TRUE(assets.entries().empty());
        }
    }
    EXPECT_TRUE(assets.findByPath("props/chair/chair.gltf"));
    EXPECT_EQ(tree->currentItem()->text(0), "chair.gltf");
    EXPECT_TRUE(tree->currentItem()->parent()->isExpanded());
    const auto second = kc::Path::join(root, "desk.gltf");
    ASSERT_TRUE(files.writeFile(second, R"({"asset":{"version":"2.0"}})"));
    ASSERT_EQ(tree->topLevelItemCount(), 2);
    ASSERT_GT(tree->topLevelItem(1)->childCount(), 0);
    tree->setCurrentItem(tree->topLevelItem(1)->child(0));
    assets.refresh();
    ASSERT_NE(tree->currentItem(), nullptr);
    EXPECT_EQ(tree->currentItem()->text(0), "Cube");
    QTimer::singleShot(0, &panel, [&] {
        auto* dialog =
            qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        dialog->selectFile(QString::fromStdString(second.str()));
        static_cast<QDialog*>(dialog)->accept();
    });
    press(*add, Qt::Key_Space);
    EXPECT_TRUE(assets.findByPath("desk/desk.gltf"));
    ASSERT_NE(tree->currentItem(), nullptr);
    EXPECT_EQ(tree->currentItem()->text(0), "desk.gltf");

    const auto hdr = kc::Path::join(root, "sky.hdr");
    ASSERT_TRUE(files.writeFile(hdr, "undecoded panorama"));
    QTimer::singleShot(0, &panel, [&] {
        auto* dialog =
            qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        dialog->selectFile(QString::fromStdString(hdr.str()));
        static_cast<QDialog*>(dialog)->accept();
    });
    press(*add, Qt::Key_Space);
    const auto sky = assets.findByPath("desk/sky.hdr");
    ASSERT_TRUE(sky);
    EXPECT_EQ(sky->kind, AssetKind::panorama);
    EXPECT_EQ(tree->currentItem()->text(0), "sky.hdr");
    assets.refresh();
    EXPECT_EQ(tree->currentItem()->text(0), "sky.hdr");
}
}  // namespace
}  // namespace sl::editor
