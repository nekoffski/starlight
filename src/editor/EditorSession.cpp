#include "EditorSession.hh"

#include <QGuiApplication>
#include <QStatusBar>
#include <utility>

#include "MainWindow.hh"
#include "starlight/app/Application.hh"

#if defined(SL_USE_METAL)
#include "starlight/platform/metal/Metal.hh"
#include "viewport/ViewportWidget.hh"
#endif

namespace sl::editor {
namespace {

constexpr int frameIntervalMs = 33;

Config editorConfig() {
    Config config;
    config.paths.assets = kc::Path{SL_EDITOR_ASSET_DIR};
    return config;
}

std::unique_ptr<Application> createEngine(const Config& config) {
#if defined(SL_USE_METAL)
    if (QGuiApplication::platformName() == QStringLiteral("cocoa") &&
        NS::TransferPtr(MTL::CreateSystemDefaultDevice())) {
        return std::make_unique<Application>(config);
    }
#else
    static_cast<void>(config);
#endif
    return {};
}

}  // namespace

EditorSession::EditorSession(Project project, QSettings& settings)
    : EditorSession(std::move(project), settings, editorConfig()) {}

EditorSession::EditorSession(
    Project project, QSettings& settings, const Config& config
)
    : m_project(std::move(project)),
      m_assets(
          kc::Path::join(m_project.rootDirectory().toStdString(), "assets")
      ),
      m_engine(createEngine(config)),
      m_scene(config.renderer) {
    m_assets.refresh();
    QString startupError;
    if (m_engine) {
        startupError = initializeStarterScene(config.paths.assets);
        QObject::connect(
            &m_frameTimer, &QTimer::timeout, &m_frameTimer, [this] {
                if (const auto update = m_engine->assets().update();
                    not update) {
                    log::error("Asset update failed: {}", update.error());
                }
            }
        );
    }

    Workspace::ViewportFactory createPerspective;
#if defined(SL_USE_METAL)
    if (m_engine) {
        createPerspective = [this](QWidget* parent) {
            auto* view = new ViewportWidget(
                *m_engine, m_scene.scene(),
                m_presentation ? m_presentation->path : nullptr, parent
            );
            QObject::connect(
                &m_frameTimer, &QTimer::timeout, view,
                &ViewportWidget::drawFrame
            );
            return view;
        };
    }
#endif
    const auto sceneTitle = m_presentation ? QStringLiteral("Sunset Trail")
                                           : QStringLiteral("Untitled Scene");
    m_window = std::make_unique<MainWindow>(
        m_scene, m_assets, settings, m_project.name(), sceneTitle,
        std::move(createPerspective)
    );
    if (not startupError.isEmpty()) {
        m_window->statusBar()->showMessage(startupError);
        m_window->statusBar()->setToolTip(startupError);
    }
    m_window->show();
    if (m_engine) {
        m_frameTimer.start(frameIntervalMs);
    }
}

EditorSession::~EditorSession() { m_frameTimer.stop(); }

QString EditorSession::initializeStarterScene(const kc::Path& assetDirectory) {
    auto loaded = loadStarterScene(m_engine->assets(), m_scene);
    if (loaded) {
        m_presentation = std::move(*loaded);
        return {};
    }
    const auto error =
        QStringLiteral(
            "Could not fully load the starter scene. Check the assets "
            "and compiled shaders at %1. %2"
        )
            .arg(
                QString::fromStdString(assetDirectory.str()),
                QString::fromStdString(loaded.error().message())
            );
    log::error("{}", error.toStdString());
    return error;
}

}  // namespace sl::editor
