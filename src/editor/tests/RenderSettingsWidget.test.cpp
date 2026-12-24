#include "panels/RenderSettingsWidget.hh"

#include <gtest/gtest.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPointF>
#include <QRect>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>

#include "RenderPreferences.hh"
#include "RenderSettings.hh"
#include "RenderSettingsFixture.hh"
#include "panels/NumericField.hh"

namespace sl::editor {
namespace {

void sendKey(QWidget& widget, int code) {
    QKeyEvent event{QEvent::KeyPress, code, Qt::NoModifier};
    QApplication::sendEvent(&widget, &event);
}

void enterValue(NumericField& field, const QString& value) {
    field.setFocus();
    sendKey(field, Qt::Key_Return);
    field.selectAll();
    field.insert(value);
    sendKey(field, Qt::Key_Return);
}

void sendMouseEvent(NumericField& field, QEvent::Type type, int x) {
    const QPointF pos{static_cast<qreal>(x), 5.0};
    QMouseEvent event(
        type, pos, field.mapToGlobal(pos),
        type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
        type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
        Qt::NoModifier
    );
    QApplication::sendEvent(&field, &event);
}

TEST(RenderSettingsWidget, TogglesDependenciesAndCommitsAcceptedChanges) {
    test::RenderSettingsFixture fixture;
    auto resources = fixture.makeResources();
    ASSERT_TRUE(resources);
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    QSettings storage{directory.filePath("editor.ini"), QSettings::IniFormat};
    RenderPreferences preferences{storage, directory.path()};
    RenderSettingsWidget panel{&*resources, preferences};
    panel.resize(270, 460);
    panel.show();
    QApplication::processEvents();

    auto* hdr = panel.findChild<QCheckBox*>("hdrEnabled");
    auto* exposure = panel.findChild<NumericField*>("exposure");
    auto* bloom = panel.findChild<QCheckBox*>("bloomEnabled");
    auto* strength = panel.findChild<NumericField*>("bloomStrength");
    auto* shadows = panel.findChild<QCheckBox*>("shadowsEnabled");
    auto* directionalResolution =
        panel.findChild<QComboBox*>("directionalResolution");
    auto* point = panel.findChild<QCheckBox*>("pointShadowsEnabled");
    auto* pointResolution = panel.findChild<QComboBox*>("pointResolution");
    auto* bias = panel.findChild<NumericField*>("pointReceiverBias");
    auto* error = panel.findChild<QLabel*>("renderSettingsError");
    const bool controlsFound = hdr && exposure && bloom && strength &&
                               shadows && directionalResolution && point &&
                               pointResolution && bias && error;
    ASSERT_TRUE(controlsFound);

    auto* boundingBoxes = panel.findChild<QCheckBox*>("boundingBoxesEnabled");
    ASSERT_NE(boundingBoxes, nullptr);
    EXPECT_FALSE(boundingBoxes->isChecked());
    boundingBoxes->setChecked(true);
    EXPECT_TRUE(resources->settings().boundingBoxesEnabled);
    EXPECT_TRUE(preferences.load().boundingBoxesEnabled);
    boundingBoxes->setChecked(false);

    EXPECT_TRUE(hdr->isChecked());
    EXPECT_FALSE(bloom->isChecked());
    EXPECT_FALSE(strength->isEnabled());

    bloom->click();
    EXPECT_TRUE(strength->isEnabled());
    enterValue(*strength, "0.5");
    enterValue(*exposure, "2");
    EXPECT_EQ(resources->settings().exposure, 2.0f);
    EXPECT_EQ(resources->settings().bloomStrength, 0.5f);
    const auto accepted = resources->path();
    enterValue(*exposure, "17");
    EXPECT_TRUE(error->isVisible());
    EXPECT_EQ(resources->path(), accepted);
    EXPECT_EQ(preferences.load().exposure, 2.0f);

    enterValue(*exposure, "NaN");
    EXPECT_TRUE(error->isVisible());
    EXPECT_EQ(resources->path(), accepted);

    hdr->click();
    EXPECT_FALSE(exposure->isEnabled());
    EXPECT_FALSE(bloom->isEnabled());
    EXPECT_FALSE(strength->isEnabled());
    EXPECT_TRUE(resources->settings().bloomEnabled);
    EXPECT_TRUE(shadows->isEnabled());

    hdr->click();
    EXPECT_TRUE(exposure->isEnabled());
    EXPECT_TRUE(strength->isEnabled());

    directionalResolution->setCurrentIndex(
        directionalResolution->findData(512u)
    );
    pointResolution->setCurrentIndex(pointResolution->findData(1024u));
    enterValue(*bias, "0");
    EXPECT_EQ(resources->settings().pointReceiverBias, 0.0f);

    point->click();
    EXPECT_FALSE(pointResolution->isEnabled());
    EXPECT_FALSE(bias->isEnabled());
    EXPECT_TRUE(directionalResolution->isEnabled());

    shadows->click();
    EXPECT_FALSE(point->isEnabled());
    EXPECT_FALSE(directionalResolution->isEnabled());

    shadows->click();
    EXPECT_TRUE(directionalResolution->isEnabled());
    EXPECT_TRUE(point->isEnabled());
    EXPECT_FALSE(pointResolution->isEnabled());
    point->click();
    EXPECT_TRUE(pointResolution->isEnabled());
    EXPECT_EQ(resources->settings().directionalResolution, 512u);
    EXPECT_EQ(resources->settings().pointResolution, 1024u);
    EXPECT_EQ(preferences.load(), resources->settings());
    EXPECT_FALSE(error->isVisible());

    panel.resize(235, 300);
    QApplication::processEvents();
    auto* scroll = panel.findChild<QScrollArea*>();
    ASSERT_TRUE(scroll);
    EXPECT_GT(scroll->verticalScrollBar()->maximum(), 0);
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
    scroll->ensureWidgetVisible(bias);
    QApplication::processEvents();
    EXPECT_TRUE(scroll->viewport()->rect().contains(
        QRect{bias->mapTo(scroll->viewport(), QPoint{}), bias->size()}
    ));
}

TEST(RenderSettingsWidget, PreviewsDragAndPersistsOnlyWhenFinished) {
    test::RenderSettingsFixture fixture;
    auto resources = fixture.makeResources();
    ASSERT_TRUE(resources);
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    QSettings storage{directory.filePath("editor.ini"), QSettings::IniFormat};
    RenderPreferences preferences{storage, directory.path()};
    RenderSettingsWidget panel{&*resources, preferences};
    panel.show();
    QApplication::processEvents();

    auto* exposure = panel.findChild<NumericField*>("exposure");
    auto* hdr = panel.findChild<QCheckBox*>("hdrEnabled");
    ASSERT_TRUE(exposure && hdr);
    hdr->setFocus();
    QApplication::processEvents();
    const auto start = resources->settings();

    sendMouseEvent(*exposure, QEvent::MouseButtonPress, 2);
    sendMouseEvent(*exposure, QEvent::MouseMove, 102);
    EXPECT_FLOAT_EQ(resources->settings().exposure, start.exposure + 1.0f);
    EXPECT_EQ(preferences.load(), start);
    sendKey(*exposure, Qt::Key_Escape);
    sendMouseEvent(*exposure, QEvent::MouseButtonRelease, 102);
    EXPECT_EQ(resources->settings(), start);
    EXPECT_TRUE(storage.allKeys().isEmpty());

    sendMouseEvent(*exposure, QEvent::MouseButtonPress, 2);
    sendMouseEvent(*exposure, QEvent::MouseMove, 102);
    sendMouseEvent(*exposure, QEvent::MouseButtonRelease, 102);
    EXPECT_FLOAT_EQ(resources->settings().exposure, start.exposure + 1.0f);
    EXPECT_EQ(preferences.load(), resources->settings());
}

TEST(
    RenderSettingsWidget,
    ReportsMissingRenderingAndBloomWithoutLosingStoredIntent
) {
    test::RenderSettingsFixture fixture;
    auto resources = fixture.makeResources(
        test::RenderSettingsFixture::BloomShaderFiles::missingBlur
    );
    ASSERT_TRUE(resources);
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    QSettings storage{directory.filePath("editor.ini"), QSettings::IniFormat};
    RenderPreferences preferences{storage, directory.path()};
    const RenderSettings saved{.bloomEnabled = true};
    preferences.save(saved);
    ASSERT_TRUE(resources->apply(preferences.load()));
    {
        RenderSettingsWidget panel{&*resources, preferences};
        const auto* bloom = panel.findChild<QCheckBox*>("bloomEnabled");
        ASSERT_TRUE(bloom);
        EXPECT_TRUE(bloom->isChecked());
        EXPECT_FALSE(bloom->isEnabled());
        const auto* warning = panel.findChild<QLabel*>("renderSettingsWarning");
        ASSERT_TRUE(warning);
        EXPECT_TRUE(warning->text().contains("Bloom unavailable"));
        EXPECT_EQ(preferences.load(), saved);
    }
    RenderSettingsWidget unavailable{nullptr, preferences};
    const auto* hdr = unavailable.findChild<QCheckBox*>("hdrEnabled");
    const auto* pointResolution =
        unavailable.findChild<QComboBox*>("pointResolution");
    const auto* warning =
        unavailable.findChild<QLabel*>("renderSettingsWarning");
    ASSERT_TRUE(hdr && pointResolution && warning);
    EXPECT_FALSE(hdr->isEnabled());
    EXPECT_FALSE(pointResolution->isEnabled());
    EXPECT_TRUE(warning->text().contains("unavailable"));
}

TEST(RenderSettingsWidget, ReportsStorageFailureWhileKeepingAcceptedPath) {
    test::RenderSettingsFixture fixture;
    auto resources = fixture.makeResources();
    ASSERT_TRUE(resources);
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    QSettings storage{directory.path(), QSettings::IniFormat};
    RenderPreferences preferences{storage, directory.filePath("project")};
    RenderSettingsWidget panel{&*resources, preferences};
    const auto original = resources->path();
    auto* hdr = panel.findChild<QCheckBox*>("hdrEnabled");
    ASSERT_TRUE(hdr);
    hdr->click();
    EXPECT_FALSE(resources->settings().hdrEnabled);
    EXPECT_NE(resources->path(), original);
    const auto* warning = panel.findChild<QLabel*>("renderSettingsWarning");
    ASSERT_TRUE(warning);
    EXPECT_TRUE(warning->text().contains("session-only"));
}

}  // namespace
}  // namespace sl::editor
