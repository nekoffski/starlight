#include "Workspace.hh"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockSplitter.h>
#include <DockWidget.h>
#include <IconProvider.h>

#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>
#include <array>
#include <utility>

#include "WorkspaceIcon.hh"
#include "panels/AssetsWidget.hh"
#include "panels/InspectorWidget.hh"
#include "panels/OutlinerWidget.hh"
#include "panels/SkyWidget.hh"

namespace sl::editor {
namespace {

constexpr int layoutVersion = 1;
const auto outlinerId = QStringLiteral("outliner");
const auto inspectorId = QStringLiteral("inspector");
const auto scenesId = QStringLiteral("scenes");
const auto skyId = QStringLiteral("sky");
const auto renderSettingsId = QStringLiteral("render-settings");
const auto assetsId = QStringLiteral("assets");
const auto consoleId = QStringLiteral("console");
const auto viewportPrefix = QStringLiteral("viewport-");
const auto dockStateKey = QStringLiteral("dockState");
const auto viewportIdsKey = QStringLiteral("viewports");

QString viewportId(int number) {
    return viewportPrefix + QString::number(number);
}

QIcon panelIcon(const QString& id) {
    const auto color = QGuiApplication::palette().color(QPalette::Text);
    if (id == assetsId) {
        return WorkspaceIcon::folder(color);
    }
    if (id == skyId) {
        return WorkspaceIcon::panorama(color);
    }
    if (id == scenesId) {
        return WorkspaceIcon::scene(color);
    }

    return WorkspaceIcon::draw(color, [&](QPainter& painter) {
        if (id == outlinerId) {
            painter.drawLine(2, 3, 2, 13);
            for (int y : {3, 8, 13}) {
                painter.drawLine(2, y, 5, y);
                painter.drawRoundedRect(QRectF(6, y - 1.5, 8, 3), 1, 1);
            }
        } else if (id == inspectorId) {
            for (int y : {3, 8, 13}) {
                const int x = y == 8 ? 10 : 6;
                painter.drawLine(2, y, x - 2, y);
                painter.drawLine(x + 2, y, 14, y);
                painter.drawEllipse(QPoint(x, y), 2, 2);
            }
        } else if (id == renderSettingsId) {
            painter.drawRoundedRect(QRectF(1.5, 2.5, 13, 9), 1, 1);
            painter.drawEllipse(QRectF(5.5, 4.5, 5, 5));
            painter.drawLine(QPointF(8, 11.5), QPointF(8, 14));
            painter.drawLine(5, 14, 11, 14);
        } else if (id == consoleId) {
            painter.drawPolyline(QPolygonF{{2, 4}, {6, 8}, {2, 12}});
            painter.drawLine(8, 12, 14, 12);
        } else {
            painter.drawPolygon(QPolygonF{{1, 10}, {8, 6}, {15, 10}, {8, 14}});
            painter.drawLine(8, 2, 8, 10);
            painter.drawLine(4, 8, 12, 12);
            painter.drawLine(12, 8, 4, 12);
        }
    });
}

void configureDockIcons(const QColor& color) {
    auto& icons = ads::CDockManager::iconProvider();
    icons.registerCustomIcon(
        ads::DockAreaCloseIcon,
        WorkspaceIcon::draw(color, [](QPainter& painter) {
            painter.drawLine(4, 4, 12, 12);
            painter.drawLine(4, 12, 12, 4);
        })
    );
    icons.registerCustomIcon(
        ads::DockAreaUndockIcon,
        WorkspaceIcon::draw(color, [](QPainter& painter) {
            painter.drawRect(QRectF(6, 3, 7, 7));
            painter.drawPolyline(
                QPolygonF{{4, 6}, {3, 6}, {3, 13}, {10, 13}, {10, 12}}
            );
        })
    );
}

QWidget* viewportControls(QWidget* parent) {
    auto* controls = new QFrame(parent);
    controls->setObjectName(QStringLiteral("viewportControls"));
    auto* layout = new QHBoxLayout(controls);
    layout->setContentsMargins(8, 3, 8, 3);
    layout->setSpacing(12);
    for (const auto& text : {
             QStringLiteral("<b>Click</b> Select"),
             QStringLiteral("<b>Drag</b> Orbit"),
             QStringLiteral("<b>Shift-drag</b> Pan"),
             QStringLiteral("<b>Scroll</b> Zoom"),
         }) {
        auto* hint = new QLabel(text, controls);
        hint->setProperty("viewportHint", true);
        layout->addWidget(hint);
    }
    layout->addStretch();
    return controls;
}

}  // namespace

Workspace::Workspace(
    SceneSession& session, ProjectAssets& assets,
    const QVariantMap& savedLayout, PanelFactory createPrimaryViewport,
    PanelFactory createScenes, PanelFactory createRenderSettings,
    QWidget* parent
)
    : QWidget(parent),
      m_session(session),
      m_assets(assets),
      m_createPrimaryViewport(std::move(createPrimaryViewport)),
      m_createScenes(std::move(createScenes)),
      m_createRenderSettings(std::move(createRenderSettings)) {
    auto* hostLayout = new QVBoxLayout(this);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    using DockManager = ads::CDockManager;
    auto flags = DockManager::ConfigFlags(DockManager::DefaultNonOpaqueConfig);
    flags.setFlag(DockManager::ActiveTabHasCloseButton, false);
    flags |= DockManager::DisableStylesheet |
             DockManager::EqualSplitOnInsertion |
             DockManager::DockAreaCloseButtonClosesTab |
             DockManager::DisableTabTextEliding |
             DockManager::DockAreaDynamicTabsMenuButtonVisibility;
    DockManager::setConfigFlags(flags);
    configureDockIcons(palette().color(QPalette::PlaceholderText));
    buildDefaultLayout();
    if (savedLayout.isEmpty()) {
        sizeDefaultLayout();
    } else if (!restoreLayout(savedLayout)) {
        resetLayout();
    }
}

void Workspace::resetLayout() {
    buildDefaultLayout();
    sizeDefaultLayout();
}

void Workspace::buildDefaultLayout() {
    delete m_docks;
    m_docks = new ads::CDockManager(this);
    layout()->addWidget(m_docks);

    auto* outliner = makePanel(
        outlinerId, QStringLiteral("Outliner"), new OutlinerWidget(m_session)
    );
    auto* inspector = makePanel(
        inspectorId, QStringLiteral("Inspector"),
        new InspectorWidget(m_session, m_assets)
    );

    auto* messages = new QPlainTextEdit;
    messages->setObjectName(QStringLiteral("editorConsole"));
    messages->setReadOnly(true);
    messages->setFrameShape(QFrame::NoFrame);
    auto* console = makePanel(consoleId, QStringLiteral("Console"), messages);

    auto* center =
        m_docks->addDockWidget(ads::LeftDockWidgetArea, makeViewport(1));
    auto* right = m_docks->addDockWidget(ads::RightDockWidgetArea, outliner);
    auto* inspectorArea =
        m_docks->addDockWidget(ads::BottomDockWidgetArea, inspector, right);
    auto* sky = makePanel(
        skyId, QStringLiteral("Sky"), new SkyWidget(m_session, m_assets)
    );
    m_docks->addDockWidget(ads::CenterDockWidgetArea, sky, inspectorArea);

    auto* renderSettings = makePanel(
        renderSettingsId, QStringLiteral("Render Settings"),
        m_createRenderSettings
            ? m_createRenderSettings(this)
            : new QLabel(QStringLiteral("Render settings unavailable"))
    );
    renderSettings->setToggleViewActionMode(ads::CDockWidget::ActionModeShow);
    m_docks->addDockWidget(
        ads::CenterDockWidgetArea, renderSettings, inspectorArea
    );
    inspectorArea->setCurrentDockWidget(inspector);

    auto* bottom =
        m_docks->addDockWidget(ads::BottomDockWidgetArea, console, center);
    auto* assets = makePanel(
        assetsId, QStringLiteral("Assets"), new AssetsWidget(m_assets)
    );
    m_docks->addDockWidget(ads::CenterDockWidgetArea, assets, bottom);
    if (m_createScenes) {
        auto* scenes =
            makePanel(scenesId, QStringLiteral("Scenes"), m_createScenes(this));
        scenes->setMinimumSizeHintMode(
            ads::CDockWidget::MinimumSizeHintFromContent
        );
        m_docks->addDockWidget(ads::CenterDockWidgetArea, scenes, bottom);
    }
}

void Workspace::sizeDefaultLayout() {
    // Apply proportions after Qt lays out the new dock splitters.
    QTimer::singleShot(0, m_docks, [docks = m_docks] {
        auto* right = docks->findDockWidget(outlinerId)->dockAreaWidget();
        auto* bottom = docks->findDockWidget(consoleId)->dockAreaWidget();
        auto* columns =
            qobject_cast<QSplitter*>(right->parentSplitter()->parentWidget());
        if (columns && columns->orientation() == Qt::Horizontal) {
            columns->setSizes({900, 300});
        }
        docks->setSplitterSizes(right, {215, 535});
        docks->setSplitterSizes(bottom, {665, 85});
    });
}

ads::CDockWidget* Workspace::makePanel(
    const QString& id, const QString& title, QWidget* content
) {
    auto* panel = new ads::CDockWidget(m_docks, title);
    panel->setObjectName(id);
    panel->setIcon(panelIcon(id));
    panel->setWidget(content, ads::CDockWidget::ForceNoScrollArea);
    return panel;
}

ads::CDockWidget* Workspace::makeViewport(int number) {
    if (number == 1) {
        if (m_createPrimaryViewport) {
            auto* content = new QWidget;
            auto* layout = new QVBoxLayout(content);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(0);
            layout->addWidget(m_createPrimaryViewport(content), 1);
            layout->addWidget(viewportControls(content));
            return makePanel(
                viewportId(number), QStringLiteral("Perspective"), content
            );
        }
        auto* unavailable = new QLabel(
            QStringLiteral("Perspective rendering needs macOS and Metal")
        );
        unavailable->setAlignment(Qt::AlignCenter);
        unavailable->setWordWrap(true);
        return makePanel(
            viewportId(number), QStringLiteral("Perspective"), unavailable
        );
    }
    auto* content = new QWidget;
    auto* panel = makePanel(
        viewportId(number), QStringLiteral("Viewport %1").arg(number), content
    );
    panel->setFeature(ads::CDockWidget::DockWidgetAlwaysCloseAndDelete, true);
    return panel;
}

void Workspace::addViewport() {
    int number = 2;
    while (m_docks->findDockWidget(viewportId(number))) {
        ++number;
    }
    auto* viewport = makeViewport(number);

    const auto panels = m_docks->dockWidgetsMap();
    for (const auto& [id, panel] : panels.asKeyValueRange()) {
        if (id.startsWith(viewportPrefix) && panel->dockAreaWidget() &&
            !panel->isClosed() && !panel->isInFloatingContainer()) {
            m_docks->addDockWidget(
                ads::RightDockWidgetArea, viewport, panel->dockAreaWidget()
            );
            return;
        }
    }

    auto* console = m_docks->findDockWidget(consoleId);
    if (console->dockAreaWidget() && !console->isInFloatingContainer()) {
        m_docks->addDockWidget(
            ads::TopDockWidgetArea, viewport, console->dockAreaWidget()
        );
        return;
    }
    m_docks->addDockWidget(ads::RightDockWidgetArea, viewport);
}

void Workspace::addPanelActions(QMenu& menu) const {
    const std::array ids{outlinerId, inspectorId, skyId,    renderSettingsId,
                         consoleId,  assetsId,    scenesId, viewportId(1)};
    for (const auto& id : ids) {
        if (auto* panel = m_docks->findDockWidget(id)) {
            menu.addAction(panel->toggleViewAction());
        }
    }
}

QVariantMap Workspace::saveLayout() const {
    QStringList viewports;
    for (const auto& id : m_docks->dockWidgetsMap().keys()) {
        if (id.startsWith(viewportPrefix) && id != viewportId(1)) {
            viewports.append(id);
        }
    }
    return {
        {dockStateKey, m_docks->saveState(layoutVersion)},
        {viewportIdsKey, viewports},
    };
}

bool Workspace::restoreLayout(const QVariantMap& savedLayout) {
    auto* center = m_docks->findDockWidget(viewportId(1))->dockAreaWidget();
    const auto viewports = savedLayout.value(viewportIdsKey).toStringList();
    for (const auto& id : viewports) {
        const auto number = id.mid(viewportPrefix.size()).toInt();
        if (number < 2 || id != viewportId(number) ||
            m_docks->findDockWidget(id)) {
            return false;
        }
        m_docks->addDockWidget(
            ads::CenterDockWidgetArea, makeViewport(number), center
        );
    }
    return m_docks->restoreState(
        savedLayout.value(dockStateKey).toByteArray(), layoutVersion
    );
}

}  // namespace sl::editor
