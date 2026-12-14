#include "Workspace.hh"

#include <DockManager.h>
#include <DockWidget.h>

#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <array>
#include <utility>

#include "panels/InspectorWidget.hh"
#include "panels/OutlinerWidget.hh"

namespace sl::editor {
namespace {

constexpr int layoutVersion = 1;
const auto outlinerId = QStringLiteral("outliner");
const auto inspectorId = QStringLiteral("inspector");
const auto consoleId = QStringLiteral("console");
const auto viewportPrefix = QStringLiteral("viewport-");
const auto dockStateKey = QStringLiteral("dockState");
const auto viewportIdsKey = QStringLiteral("viewports");

QString viewportId(int number) {
    return viewportPrefix + QString::number(number);
}

const auto dockStyle = QStringLiteral(R"(
    ads--CDockContainerWidget,
    ads--CDockAreaTitleBar { background: palette(window); }
    ads--CDockSplitter::handle { background: palette(shadow); }
    ads--CDockWidget { background: palette(base); }
    ads--CDockWidgetTab { padding: 2px 6px; }
    ads--CDockWidgetTab[activeTab="true"] { background: palette(mid); }
    ads--CTitleBarButton { border: none; padding: 2px; }
    ads--CTitleBarButton:hover { background: palette(mid); }
)");

}  // namespace

Workspace::Workspace(
    SceneSession& session, const QVariantMap& savedLayout,
    ViewportFactory createPrimaryViewport, QWidget* parent
)
    : QWidget(parent),
      m_session(session),
      m_createPrimaryViewport(std::move(createPrimaryViewport)) {
    auto* hostLayout = new QVBoxLayout(this);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    using DockManager = ads::CDockManager;
    auto flags = DockManager::ConfigFlags(DockManager::DefaultNonOpaqueConfig);
    flags.setFlag(DockManager::ActiveTabHasCloseButton, false);
    flags |= DockManager::DisableStylesheet |
             DockManager::EqualSplitOnInsertion |
             DockManager::DockAreaCloseButtonClosesTab |
             DockManager::DockAreaDynamicTabsMenuButtonVisibility;
    DockManager::setConfigFlags(flags);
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
    m_docks->setStyleSheet(dockStyle);
    layout()->addWidget(m_docks);

    auto* outliner = makePanel(
        outlinerId, QStringLiteral("Outliner"), new OutlinerWidget(m_session)
    );
    auto* inspector = makePanel(
        inspectorId, QStringLiteral("Inspector"), new InspectorWidget(m_session)
    );
    auto* messages = new QPlainTextEdit;
    messages->setReadOnly(true);
    messages->setFrameShape(QFrame::NoFrame);
    auto* console = makePanel(consoleId, QStringLiteral("Console"), messages);

    auto* center =
        m_docks->addDockWidget(ads::LeftDockWidgetArea, makeViewport(1));
    m_docks->addDockWidget(ads::LeftDockWidgetArea, outliner);
    m_docks->addDockWidget(ads::RightDockWidgetArea, inspector);
    m_docks->addDockWidget(ads::BottomDockWidgetArea, console, center);
}

void Workspace::sizeDefaultLayout() {
    // Apply proportions after Qt lays out the new dock splitters.
    QTimer::singleShot(0, m_docks, [docks = m_docks] {
        auto* left = docks->findDockWidget(outlinerId)->dockAreaWidget();
        auto* bottom = docks->findDockWidget(consoleId)->dockAreaWidget();
        docks->setSplitterSizes(left, {230, 690, 280});
        docks->setSplitterSizes(bottom, {585, 175});
    });
}

ads::CDockWidget* Workspace::makePanel(
    const QString& id, const QString& title, QWidget* content
) {
    auto* panel = new ads::CDockWidget(m_docks, title);
    panel->setObjectName(id);
    panel->setWidget(content, ads::CDockWidget::ForceNoScrollArea);
    return panel;
}

ads::CDockWidget* Workspace::makeViewport(int number) {
    if (number == 1) {
        if (m_createPrimaryViewport) {
            return makePanel(
                viewportId(number), QStringLiteral("Perspective"),
                m_createPrimaryViewport(this)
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
    content->setStyleSheet(QStringLiteral("background: #191c21;"));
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
    const std::array ids{outlinerId, inspectorId, consoleId, viewportId(1)};
    for (const auto& id : ids) {
        menu.addAction(m_docks->findDockWidget(id)->toggleViewAction());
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
