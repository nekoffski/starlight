#include <QApplication>
#include <QStatusBar>
#include <QTimer>
#include <memory>
#include <utility>

#include "EditorTheme.hh"
#include "MainWindow.hh"
#include "scene/SceneSession.hh"
#include "scene/StarterScene.hh"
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

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("Starlight"));
    app.setApplicationName(QStringLiteral("starlight-editor"));
    app.setApplicationDisplayName(QStringLiteral("Starlight Editor"));
    sl::editor::applyEditorTheme(app);

    sl::log::init({.level = sl::log::Level::info});
    sl::Config config;
    config.paths.assets = kc::Path{SL_EDITOR_ASSET_DIR};
    auto engine = createEngine(config);
    sl::editor::SceneSession session{config.renderer};
    sl::Opt<sl::editor::StarterPresentation> presentation;
    QString startupError;
    QTimer frameTimer;
    if (engine) {
        auto loaded = sl::editor::loadStarterScene(engine->assets(), session);
        if (loaded) {
            presentation = std::move(*loaded);
        } else {
            startupError =
                QStringLiteral(
                    "Could not fully load the starter scene. Check the assets "
                    "and "
                    "compiled shaders at %1. %2"
                )
                    .arg(
                        QString::fromStdString(config.paths.assets.str()),
                        QString::fromStdString(loaded.error().message())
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
                *engine, session.scene(),
                presentation ? presentation->path : nullptr, parent
            );
            QObject::connect(
                &frameTimer, &QTimer::timeout, view,
                &sl::editor::ViewportWidget::drawFrame
            );
            return view;
        };
    }
#endif
    sl::editor::MainWindow window{
        session,
        presentation ? QStringLiteral("Sunset Trail")
                     : QStringLiteral("Untitled Scene"),
        std::move(createPerspective),
    };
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
