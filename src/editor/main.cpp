#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QStatusBar>
#include <QTimer>
#include <memory>
#include <utility>

#include "MainWindow.hh"
#include "scene/SceneSession.hh"
#include "starlight/app/Application.hh"

#if defined(SL_USE_METAL)
#include "starlight/platform/metal/Metal.hh"
#include "viewport/ViewportWidget.hh"
#endif

namespace {

constexpr int frameIntervalMs = 33;

std::unique_ptr<sl::Application> createEngine(const sl::Config& config) {
#if defined(SL_USE_METAL)
    if (QApplication::platformName() == QStringLiteral("cocoa") &&
        NS::TransferPtr(MTL::CreateSystemDefaultDevice())) {
        return std::make_unique<sl::Application>(config);
    }
#else
    static_cast<void>(config);
#endif
    return {};
}

sl::Result<sl::ModelRef> loadStarterModel(sl::AssetSystem& assets) {
    const auto shader =
        assets.loadShader("shaders/metallic_roughness.metallib");
    if (not shader) {
        return sl::Error::unexpected(shader.error());
    }
    if (const auto ready = assets.waitForPending(); not ready) {
        return sl::Error::unexpected(ready.error());
    }
    return assets.loadModel("models/trail_marker/trail_marker.glb", *shader);
}

void applyEditorPalette(QApplication& app) {
    app.setStyle(QStringLiteral("Fusion"));
    auto palette = app.palette();
    const QColor text{0xe0e3e7};
    palette.setColor(QPalette::Window, QColor{0x272a30});
    palette.setColor(QPalette::Base, QColor{0x202329});
    palette.setColor(QPalette::AlternateBase, QColor{0x292d34});
    palette.setColor(QPalette::Button, QColor{0x30353d});
    palette.setColor(QPalette::Mid, QColor{0x363c45});
    palette.setColor(QPalette::Shadow, QColor{0x171a1f});
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::Highlight, QColor{0x376b98});
    palette.setColor(QPalette::HighlightedText, QColor{0xffffff});
    app.setPalette(palette);
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("Starlight"));
    app.setApplicationName(QStringLiteral("starlight-editor"));
    app.setApplicationDisplayName(QStringLiteral("Starlight Editor"));
    applyEditorPalette(app);

    sl::log::init({.level = sl::log::Level::info});
    sl::Config config;
    config.paths.assets = kc::Path{SL_EDITOR_ASSET_DIR};
    auto engine = createEngine(config);
    sl::editor::SceneSession session{config.renderer};
    QString startupError;
    QTimer frameTimer;
    if (engine) {
        auto model = loadStarterModel(engine->assets());
        const auto seeded =
            model ? session.seedStarterScene(std::move(*model))
                  : sl::Result<void>{sl::Error::unexpected(model.error())};
        if (not seeded) {
            startupError =
                QStringLiteral(
                    "Could not load the starter scene. Check the assets and "
                    "compiled shaders at %1. %2"
                )
                    .arg(
                        QString::fromStdString(config.paths.assets.str()),
                        QString::fromStdString(seeded.error().message())
                    );
            sl::log::error("{}", startupError.toStdString());
        }
        QObject::connect(&frameTimer, &QTimer::timeout, &frameTimer, [&] {
            const auto update = engine->assets().update();
            if (not update) {
                sl::log::error("Asset update failed: {}", update.error());
            }
        });
    }
    sl::editor::Workspace::ViewportFactory createPerspective;
#if defined(SL_USE_METAL)
    if (engine) {
        createPerspective = [&](QWidget* parent) {
            auto* view = new sl::editor::ViewportWidget(
                *engine, session.scene(), parent
            );
            QObject::connect(
                &frameTimer, &QTimer::timeout, view,
                &sl::editor::ViewportWidget::drawFrame
            );
            return view;
        };
    }
#endif
    sl::editor::MainWindow window{session, std::move(createPerspective)};
    if (not startupError.isEmpty()) {
        window.statusBar()->showMessage(startupError);
        window.statusBar()->setToolTip(startupError);
    }
    window.show();
    if (engine) {
        frameTimer.start(frameIntervalMs);
    }
    const auto exitCode = app.exec();
    frameTimer.stop();
    return exitCode;
}
