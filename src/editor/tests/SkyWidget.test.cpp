#include "panels/SkyWidget.hh"

#include <gtest/gtest.h>

#include <QApplication>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <array>
#include <kcore/io/FileSystem.hh>
#include <memory>

#include "ShaderFixture.hh"
#include "TestAssetRenderer.hh"
#include "panels/ModelPickerDialog.hh"
#include "panels/PanoramaPickerDialog.hh"
#include "project/Project.hh"
#include "project/ProjectAssets.hh"
#include "project/ProjectScenes.hh"
#include "scene/SceneDocument.hh"
#include "scene/SceneSession.hh"
#include "starlight/asset/AssetSystem.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"

namespace sl::editor {
namespace {

constexpr f32 nearPlane = ForwardPointShadowSettings{}.nearPlane;
constexpr auto skyShader = "shaders/sky/skybox.metallib";

class SceneSkyboxes : public testing::Test {
   protected:
    QTemporaryDir directory;
    kc::FileSystem files;
    Config config;
    test::TestAssetRenderer renderer{4};
    Opt<Project> project;
    std::unique_ptr<ProjectAssets> catalog;
    std::unique_ptr<ProjectScenes> scenes;
    std::unique_ptr<AssetSystem> assets;

    void SetUp() override {
        ASSERT_TRUE(directory.isValid());
        config.paths.assets =
            kc::Path::join(directory.path().toStdString(), "engine");
        ASSERT_TRUE(
            test::ShaderFixture::writeSkybox(
                kc::Path::join(config.paths.assets, skyShader)
            )
        );
        auto created = Project::create(directory.path(), "Sky");
        ASSERT_TRUE(created);
        project = std::move(*created);
        catalog = std::make_unique<ProjectAssets>(path("assets"));
        scenes = std::make_unique<ProjectScenes>(
            project->rootDirectory().toStdString()
        );
        assets = std::make_unique<AssetSystem>(config, renderer.proxy());

        ASSERT_TRUE(writeHdr("warm.hdr", {8, 4, 2, 136, 8, 4, 2, 136}));
        ASSERT_TRUE(writeHdr("cool.hdr", {2, 4, 8, 136, 2, 4, 8, 136}));
        catalog->refresh();
    }

    kc::Path path(const Str& relative) const {
        return kc::Path::join(project->rootDirectory().toStdString(), relative);
    }

    Result<void> writeHdr(const Str& name, const std::array<Byte, 8>& bytes) {
        Str hdr = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
        hdr.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return files.writeFile(path("assets/" + name), hdr);
    }

    SceneAssetLoadContext assetLoadContext() {
        return {
            *assets,
            [this](const AssetGuid& guid, AssetKind expected) {
                return catalog->resolve(guid, expected);
            },
            test::testModelShader
        };
    }
};

TEST_F(SceneSkyboxes, CommitsOneEditAndRetiresOnlyDisplacedPanoramas) {
    auto parameters = assetLoadContext();
    SceneSession session{nearPlane, {}, parameters};
    SceneDocument document(
        *project, *scenes, session, SceneSerializer{*assets, parameters.lookup}
    );
    const auto warm = catalog->findByPath("warm.hdr");
    const auto cool = catalog->findByPath("cool.hdr");
    ASSERT_TRUE(warm && cool);

    ASSERT_TRUE(session.addEntity());
    const auto selection = session.selectedEntity();
    const auto initial = session.revision();
    int edits = 0;
    int changes = 0;
    QObject::connect(&session, &SceneSession::sceneEdited, [&] { ++edits; });
    QObject::connect(&session, &SceneSession::skyboxChanged, [&] {
        ++changes;
    });
    ASSERT_TRUE(session.clearSkybox());
    EXPECT_EQ(session.revision(), initial);
    ASSERT_TRUE(session.setSkybox(warm->guid, initial));
    EXPECT_EQ(session.revision(), initial + 1);
    EXPECT_EQ(session.skyboxSource(), SkyboxSource{warm->guid});
    EXPECT_EQ(session.selectedEntity(), selection);
    EXPECT_EQ(edits, 1);
    EXPECT_EQ(changes, 1);
    EXPECT_TRUE(document.isDirty());

    ASSERT_TRUE(session.setSkybox(warm->guid, session.revision()));
    EXPECT_FALSE(session.setSkybox(cool->guid, initial));
    renderer.failNextSampler();
    EXPECT_FALSE(session.setSkybox(cool->guid, session.revision()));
    EXPECT_EQ(session.skyboxSource(), SkyboxSource{warm->guid});
    EXPECT_EQ(session.revision(), initial + 1);
    EXPECT_EQ(session.scene().resources().descriptions().size(), 1u);

    ASSERT_TRUE(session.setSkybox(cool->guid, session.revision()));
    EXPECT_EQ(session.skyboxSource(), SkyboxSource{cool->guid});
    EXPECT_EQ(edits, 2);
    EXPECT_EQ(changes, 2);
    EXPECT_EQ(session.scene().resources().descriptions().size(), 1u);
    ASSERT_TRUE(assets->waitForPending());
    EXPECT_EQ(renderer.textureCount(), 1u);
    EXPECT_EQ(renderer.samplerCount(), 1u);
    ASSERT_TRUE(files.remove(path("assets/warm.hdr")));
    ASSERT_TRUE(document.saveAs(
        document.revision(), {"scenes/sky.scene", SceneWriteMode::createNew}
    ));
    EXPECT_FALSE(document.isDirty());
    ASSERT_TRUE(document.newScene({document.revision()}));
    EXPECT_FALSE(session.skyboxSource());
    ASSERT_TRUE(document.openScene("scenes/sky.scene", {document.revision()}));
    EXPECT_EQ(session.skyboxSource(), SkyboxSource{cool->guid});
    EXPECT_FALSE(document.isDirty());
    EXPECT_TRUE(session.scene().usesPanoramaLighting());

    ASSERT_TRUE(files.remove(path("assets/cool.hdr")));
    EXPECT_FALSE(document.openScene("scenes/sky.scene", {document.revision()}));
    EXPECT_EQ(session.skyboxSource(), SkyboxSource{cool->guid});
    EXPECT_FALSE(document.isDirty());
    ASSERT_TRUE(session.clearSkybox());
    EXPECT_TRUE(document.isDirty());
    EXPECT_FALSE(session.skyboxSource());
    EXPECT_TRUE(session.scene().resources().descriptions().empty());
    EXPECT_EQ(
        session.scene().diffuseIrradiance().coefficients,
        DiffuseIrradiance{}.coefficients
    );
    ASSERT_TRUE(document.save(document.revision()));
    ASSERT_TRUE(document.openScene("scenes/sky.scene", {document.revision()}));
    EXPECT_FALSE(session.skyboxSource());
}

TEST_F(SceneSkyboxes, RejectsIncompatibleShaderAndSceneChangesDuringLookup) {
    const auto sky = catalog->findByPath("warm.hdr");
    ASSERT_TRUE(sky);
    ASSERT_TRUE(
        test::ShaderFixture::write(
            kc::Path::join(config.paths.assets, skyShader)
        )
    );
    SceneSession* current = nullptr;
    auto parameters = assetLoadContext();
    bool editInLookup = false;
    const auto lookup = parameters.lookup;
    parameters.lookup = [&](const AssetGuid& guid, AssetKind expected) {
        if (editInLookup) {
            EXPECT_FALSE(current->clearSkybox());
            EXPECT_TRUE(current->addEntity());
        }
        return lookup(guid, expected);
    };
    SceneSession session{nearPlane, {}, parameters};
    current = &session;
    EXPECT_FALSE(session.setSkybox(sky->guid, session.revision()));
    EXPECT_EQ(session.revision(), 0u);
    EXPECT_TRUE(session.scene().resources().descriptions().empty());

    ASSERT_TRUE(assets->waitForPending());
    ASSERT_TRUE(
        test::ShaderFixture::writeSkybox(
            kc::Path::join(config.paths.assets, skyShader)
        )
    );
    editInLookup = true;
    EXPECT_FALSE(session.setSkybox(sky->guid, session.revision()));
    EXPECT_EQ(session.revision(), 1u);
    EXPECT_FALSE(session.skyboxSource());
    editInLookup = false;
    ASSERT_TRUE(session.setSkybox(sky->guid, session.revision()));
    EXPECT_EQ(session.revision(), 2u);
}

using SkyWidgetTest = SceneSkyboxes;

TEST_F(SkyWidgetTest, FiltersPickerAndPreservesCancelAndSelection) {
    ASSERT_TRUE(files.touch(path("assets/model.glb")));
    catalog->refresh();
    SceneSession session{nearPlane, {}, assetLoadContext()};
    SkyWidget panel{session, *catalog};
    panel.resize(230, 160);
    panel.show();
    QApplication::processEvents();

    auto* choose = panel.findChild<QPushButton*>("chooseSkybox");
    auto* clear = panel.findChild<QPushButton*>("clearSkybox");
    auto* source = panel.findChild<QLabel*>("skyboxSource");
    ASSERT_TRUE(choose && clear && source);
    EXPECT_TRUE(choose->isEnabled());
    EXPECT_FALSE(clear->isEnabled());
    EXPECT_EQ(source->text(), "None");

    const auto interact = [&](bool cancel) {
        QTimer::singleShot(0, &panel, [&] {
            auto* dialog = QApplication::activeModalWidget();
            ASSERT_TRUE(dialog);
            auto* tree = dialog->findChild<QTreeWidget*>("panoramaChoices");
            ASSERT_TRUE(tree);
            EXPECT_EQ(tree->topLevelItemCount(), 2);
            EXPECT_EQ(tree->topLevelItem(0)->text(0), "cool.hdr");
            auto* actions = dialog->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(actions);
            actions
                ->button(
                    cancel ? QDialogButtonBox::Cancel : QDialogButtonBox::Ok
                )
                ->click();
        });
        choose->click();
    };
    interact(true);
    EXPECT_FALSE(session.skyboxSource());
    interact(false);
    EXPECT_EQ(source->toolTip(), "cool.hdr");
    EXPECT_TRUE(clear->isEnabled());
    const Str longName = Str(100, 'x') + "-cool.hdr";
    ASSERT_TRUE(
        files.rename(path("assets/cool.hdr"), path("assets/" + longName))
    );
    ASSERT_TRUE(files.rename(
        path("assets/cool.hdr.meta"), path("assets/" + longName + ".meta")
    ));
    catalog->refresh();
    QApplication::processEvents();
    EXPECT_EQ(source->toolTip(), QString::fromStdString(longName));
    EXPECT_EQ(source->accessibleName(), source->toolTip());
    EXPECT_NE(source->text(), source->toolTip());

    clear->click();
    EXPECT_FALSE(clear->isEnabled());
    EXPECT_EQ(source->text(), "None");
    EXPECT_FALSE(panel.grab().isNull());

    ModelPickerDialog models(*catalog);
    auto* choices = models.findChild<QTreeWidget*>();
    ASSERT_TRUE(choices);
    EXPECT_EQ(choices->topLevelItem(1)->childCount(), 1);
}

TEST_F(SkyWidgetTest, RejectsStalePickerAndCanRetry) {
    SceneSession session{nearPlane, {}, assetLoadContext()};
    SkyWidget panel{session, *catalog};
    panel.resize(230, 160);
    panel.show();
    auto* choose = panel.findChild<QPushButton*>("chooseSkybox");
    auto* error = panel.findChild<QLabel*>("skyboxError");
    ASSERT_TRUE(choose && error);

    QTimer::singleShot(0, &panel, [&] {
        auto* dialog = QApplication::activeModalWidget();
        ASSERT_TRUE(dialog);
        ASSERT_TRUE(session.addEntity());
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        ASSERT_TRUE(buttons);
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    choose->click();
    EXPECT_FALSE(session.skyboxSource());
    EXPECT_TRUE(error->isVisible());
    EXPECT_TRUE(error->text().contains("Scene changed"));

    QTimer::singleShot(0, &panel, [&] {
        auto* dialog = QApplication::activeModalWidget();
        ASSERT_TRUE(dialog);
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        ASSERT_TRUE(buttons);
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    choose->click();
    EXPECT_TRUE(session.skyboxSource());
    EXPECT_FALSE(error->isVisible());
}

TEST_F(SkyWidgetTest, DisplaysEmptyCatalogAndUnavailableBackend) {
    ASSERT_TRUE(files.remove(path("assets/warm.hdr")));
    ASSERT_TRUE(files.remove(path("assets/cool.hdr")));
    catalog->refresh();
    PanoramaPickerDialog picker(*catalog);
    auto* actions = picker.findChild<QDialogButtonBox*>();
    ASSERT_TRUE(actions);
    EXPECT_FALSE(actions->button(QDialogButtonBox::Ok)->isEnabled());

    SceneSession session{nearPlane};
    SkyWidget panel{session, *catalog};
    ASSERT_TRUE(panel.findChild<QPushButton*>("chooseSkybox"));
    EXPECT_FALSE(panel.findChild<QPushButton*>("chooseSkybox")->isEnabled());
}

}  // namespace
}  // namespace sl::editor
