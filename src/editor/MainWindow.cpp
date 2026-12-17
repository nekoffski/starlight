#include "MainWindow.hh"

#include <QAction>
#include <QCloseEvent>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>
#include <utility>

#include "WorkspaceIcon.hh"

namespace sl::editor {
namespace {

const auto workspaceLayoutKey = QStringLiteral("workspace/layout");

}  // namespace

MainWindow::MainWindow(
    SceneSession& session, ProjectAssets& assets, QSettings& settings,
    const QString& projectName, const QString& sceneTitle,
    Workspace::ViewportFactory createPrimaryViewport
)
    : m_settings(settings),
      m_workspace(new Workspace(
          session, assets, m_settings.value(workspaceLayoutKey).toMap(),
          std::move(createPrimaryViewport), this
      )) {
    setWindowTitle(QStringLiteral("%1 — %2").arg(
        projectName, QGuiApplication::applicationDisplayName()
    ));
    resize(1200, 760);
    auto* content = new QWidget(this);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* commandBar = new QFrame(content);
    commandBar->setObjectName(QStringLiteral("editorCommandBar"));
    auto* commands = new QHBoxLayout(commandBar);
    commands->setContentsMargins(8, 4, 8, 4);
    commands->setSpacing(4);
    auto* title = new QLabel(sceneTitle, commandBar);
    title->setObjectName(QStringLiteral("sceneTitle"));
    title->setTextFormat(Qt::PlainText);

    auto* panelsButton = new QToolButton(commandBar);
    panelsButton->setObjectName(QStringLiteral("panelMenu"));
    panelsButton->setText(QStringLiteral("Panels"));
    const auto iconColor = palette().color(QPalette::Text);
    panelsButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    panelsButton->setIconSize(QSize{16, 16});
    panelsButton->setIcon(WorkspaceIcon::draw(iconColor, [](QPainter& painter) {
        painter.drawRoundedRect(QRectF(1.5, 2.5, 13, 11), 1, 1);
        painter.drawLine(10, 3, 10, 13);
        painter.drawLine(10, 8, 14, 8);
    }));
    panelsButton->setPopupMode(QToolButton::InstantPopup);
    commands->addWidget(panelsButton);
    auto* resetButton =
        new QPushButton(QStringLiteral("Reset Layout"), commandBar);
    resetButton->setIconSize(QSize{16, 16});
    resetButton->setIcon(WorkspaceIcon::draw(iconColor, [](QPainter& painter) {
        painter.drawArc(QRectF(2.5, 2.5, 11, 11), 150 * 16, -295 * 16);
        painter.drawPolyline(QPolygonF{{3, 2}, {3, 6}, {7, 6}});
    }));
    resetButton->setObjectName(QStringLiteral("resetWorkspace"));
    connect(
        resetButton, &QPushButton::clicked, m_workspace, &Workspace::resetLayout
    );
    commands->addWidget(resetButton);
    commands->addStretch();
    commands->addWidget(title);
    layout->addWidget(commandBar);
    layout->addWidget(m_workspace, 1);
    setCentralWidget(content);

    auto* fileMenu = menuBar()->addMenu(QStringLiteral("&File"));
    auto* quitAction = fileMenu->addAction(QStringLiteral("&Quit"));
    quitAction->setMenuRole(QAction::QuitRole);
    quitAction->setShortcuts(QKeySequence::Quit);
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    auto* workspaceMenu = menuBar()->addMenu(QStringLiteral("&Workspace"));
    auto* addViewport =
        workspaceMenu->addAction(QStringLiteral("Add &Viewport"));
    connect(
        addViewport, &QAction::triggered, m_workspace, &Workspace::addViewport
    );
    auto* panels = workspaceMenu->addMenu(QStringLiteral("&Panels"));
    panelsButton->setMenu(panels);
    connect(panels, &QMenu::aboutToShow, this, [this, panels] {
        panels->clear();
        m_workspace->addPanelActions(*panels);
    });
    workspaceMenu->addSeparator();
    auto* reset = workspaceMenu->addAction(QStringLiteral("&Reset Layout"));
    connect(reset, &QAction::triggered, m_workspace, &Workspace::resetLayout);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    QMainWindow::closeEvent(event);
    if (event->isAccepted()) {
        m_settings.setValue(workspaceLayoutKey, m_workspace->saveLayout());
    }
}

}  // namespace sl::editor
