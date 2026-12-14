#include "MainWindow.hh"

#include <QAction>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <utility>

namespace sl::editor {
namespace {

const auto workspaceLayoutKey = QStringLiteral("workspace/layout");

}  // namespace

MainWindow::MainWindow(
    SceneSession& session, Workspace::ViewportFactory createPrimaryViewport
)
    : m_workspace(new Workspace(
          session, QSettings{}.value(workspaceLayoutKey).toMap(),
          std::move(createPrimaryViewport), this
      )) {
    setWindowTitle(QGuiApplication::applicationDisplayName());
    resize(1200, 760);
    setCentralWidget(m_workspace);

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
        QSettings{}.setValue(workspaceLayoutKey, m_workspace->saveLayout());
    }
}

}  // namespace sl::editor
