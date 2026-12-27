#include "EditorSession.hh"

#include <QGuiApplication>
#include <QStatusBar>
#include <utility>

#include "MainWindow.hh"
#include "RenderSettings.hh"
#include "panels/RenderSettingsWidget.hh"
#include "starlight/app/Application.hh"
#include "starlight/core/Config.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"

#if defined(SL_USE_METAL)
#include <QHBoxLayout>

#include "starlight/platform/metal/Metal.hh"
#include "viewport/GizmoToolbar.hh"
#include "viewport/ViewportWidget.hh"
#endif

namespace sl::editor {
namespace {

constexpr int frameIntervalMs = 33;
constexpr f32 pointShadowNearPlane = ForwardPointShadowSettings{}.nearPlane;
const Str modelShaderPath = "shaders/metallic_roughness.metallib";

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

Opt<SceneAssetLoadContext> makeSceneAssetLoadContext(
    Application* engine, ProjectAssets& catalog
) {
    if (not engine) {
        return {};
    }
    return SceneAssetLoadContext{
        engine->assets(),
        [&catalog](const AssetGuid& guid, AssetKind expected) {
            return catalog.resolve(guid, expected);
        },
        modelShaderPath
    };
}

SceneSerializer makeSerializer(Application* engine, ProjectAssets& catalog) {
    if (not engine) {
        return SceneSerializer{};
    }
    return SceneSerializer{
        engine->assets(),
        [&catalog](const AssetGuid& guid, AssetKind expected) {
            return catalog.resolve(guid, expected);
        }
    };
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
      m_scenes(m_project.rootDirectory().toStdString()),
      m_engine(createEngine(config)),
      m_scene(
          pointShadowNearPlane, config.renderer,
          makeSceneAssetLoadContext(m_engine.get(), m_assets)
      ),
      m_document(
          m_project, m_scenes, m_scene, makeSerializer(m_engine.get(), m_assets)
      ),
      m_renderPreferences(settings, m_project.rootDirectory()) {
    m_assets.refresh();
    m_scenes.refresh();

    const auto renderSettings = m_renderPreferences.load();
    QString startupError;
    if (m_engine) {
        startupError = initializeRendering(config.paths.assets, renderSettings);

        QObject::connect(
            &m_frameTimer, &QTimer::timeout, &m_frameTimer, [this] {
                if (const auto update = m_engine->assets().update();
                    not update) {
                    log::error("Asset update failed: {}", update.error());
                }
            }
        );
    }

    Workspace::PanelFactory createPerspective;
#if defined(SL_USE_METAL)
    if (m_engine) {
        createPerspective = [this](QWidget* parent) {
            auto* content = new QWidget(parent);
            auto* row = new QHBoxLayout(content);
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(0);

            auto* toolbar = new GizmoToolbar(content);
            auto* view = new ViewportWidget(
                *m_engine, m_scene,
                m_renderResources ? &*m_renderResources : nullptr, content
            );

            row->addWidget(toolbar);
            row->addWidget(view, 1);

            view->bindToolbar(*toolbar);
            QObject::connect(
                &m_frameTimer, &QTimer::timeout, view,
                &ViewportWidget::drawFrame
            );

            return content;
        };
    }
#endif
    m_window = std::make_unique<MainWindow>(
        m_scene, m_assets, m_document, m_scenes, settings, m_project.name(),
        std::move(createPerspective), [this](QWidget* parent) {
            return new RenderSettingsWidget(
                m_renderResources ? &*m_renderResources : nullptr,
                m_renderPreferences, parent
            );
        }
    );

    if (const auto restored = m_document.restoreActiveScene(); not restored) {
        if (not startupError.isEmpty()) {
            startupError += QStringLiteral("\n");
        }
        startupError += QString::fromStdString(restored.error().message());
    }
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

QString EditorSession::initializeRendering(
    const kc::Path& assetDirectory, const RenderSettings& settings
) {
    auto loaded = EditorRenderResources::create(
        m_engine->assets(), modelShaderPath, pointShadowNearPlane
    );
    if (loaded) {
        m_renderResources.emplace(std::move(*loaded));
        if (const auto restored = m_renderResources->apply(settings);
            not restored) {
            return QStringLiteral(
                       "Could not restore render settings. Using defaults. %1"
            )
                .arg(QString::fromStdString(restored.error().message()));
        }
        return {};
    }
    const auto error =
        QStringLiteral(
            "Could not initialize the editor render path. Check the "
            "compiled shaders at %1. %2"
        )
            .arg(
                QString::fromStdString(assetDirectory.str()),
                QString::fromStdString(loaded.error().message())
            );
    log::error("{}", error.toStdString());
    return error;
}

}  // namespace sl::editor
