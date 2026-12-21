#include "MainWindow.hh"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPalette>
#include <QPointF>
#include <QPolygonF>
#include <QPushButton>
#include <QRectF>
#include <QSettings>
#include <QSize>
#include <QSizePolicy>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <kcore/io/FileSystem.hh>
#include <utility>

#include "WorkspaceIcon.hh"
#include "panels/ScenesWidget.hh"
#include "scene/SceneDocument.hh"
#include "scene/SceneFileActions.hh"

namespace sl::editor {
namespace {

const auto workspaceLayoutKey = QStringLiteral("workspace/layout");

}  // namespace

MainWindow::MainWindow(
    SceneSession& session, ProjectAssets& assets, SceneDocument& document,
    const ProjectScenes& scenes, QSettings& settings,
    const QString& projectName, Workspace::PanelFactory createPrimaryViewport,
    Workspace::PanelFactory createRenderSettings
)
    : m_settings(settings),
      m_document(document),
      m_fileActions(new SceneFileActions(*this, document, scenes)),
      m_workspace(new Workspace(
          session, assets, m_settings.value(workspaceLayoutKey).toMap(),
          std::move(createPrimaryViewport),
          [this, &scenes, &document](QWidget* parent) {
              const auto color = palette().color(QPalette::Text);
              return new ScenesWidget(
                  scenes, document, *m_fileActions,
                  WorkspaceIcon::folder(color), WorkspaceIcon::scene(color),
                  parent
              );
          },
          std::move(createRenderSettings), this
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

    m_sceneTitle = new QLabel(commandBar);
    m_sceneTitle->setObjectName(QStringLiteral("sceneTitle"));
    m_sceneTitle->setTextFormat(Qt::PlainText);
    m_sceneTitle->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_sceneTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_sceneTitle->setContentsMargins(8, 3, 8, 3);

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

    commands->addWidget(m_sceneTitle, 1);
    layout->addWidget(commandBar);
    layout->addWidget(m_workspace, 1);
    setCentralWidget(content);

    // The workspace panels borrow the actions. Destroy them first.
    m_fileActions->setParent(content);

    auto* fileMenu = menuBar()->addMenu(QStringLiteral("&File"));

    auto* newScene = fileMenu->addAction(QStringLiteral("&New Scene"));
    newScene->setObjectName(QStringLiteral("newScene"));
    newScene->setShortcuts(QKeySequence::New);
    connect(
        newScene, &QAction::triggered, m_fileActions,
        &SceneFileActions::newScene
    );

    auto* openScene = fileMenu->addAction(QStringLiteral("&Open Scene…"));
    openScene->setObjectName(QStringLiteral("openScene"));
    openScene->setShortcuts(QKeySequence::Open);
    connect(
        openScene, &QAction::triggered, m_fileActions,
        qOverload<>(&SceneFileActions::openScene)
    );
    fileMenu->addSeparator();

    auto* save = fileMenu->addAction(QStringLiteral("&Save"));
    save->setObjectName(QStringLiteral("saveScene"));
    save->setShortcuts(QKeySequence::Save);
    connect(
        save, &QAction::triggered, m_fileActions, &SceneFileActions::saveScene
    );

    auto* saveAs = fileMenu->addAction(QStringLiteral("Save &As…"));
    saveAs->setObjectName(QStringLiteral("saveSceneAs"));
    saveAs->setShortcuts(QKeySequence::SaveAs);
    connect(
        saveAs, &QAction::triggered, m_fileActions,
        &SceneFileActions::saveSceneAs
    );
    fileMenu->addSeparator();

    auto* quitAction = fileMenu->addAction(QStringLiteral("&Quit"));
    quitAction->setObjectName(QStringLiteral("quitEditor"));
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

    connect(
        &m_document, &SceneDocument::stateChanged, this,
        &MainWindow::updateSceneTitle
    );

    updateSceneTitle();
    qApp->installEventFilter(this);
}

void MainWindow::updateSceneTitle() {
    const auto& active = m_document.activeScene();
    const auto fullName =
        active ? QString::fromStdString(*active) : tr("Untitled Scene");
    const auto fileName =
        active
            ? QString::fromStdString(kc::Path{*active}.filenameWithExtension())
            : fullName;
    const auto suffix = m_document.isDirty() ? QStringLiteral(" *") : QString{};
    const auto status =
        m_document.isDirty() ? tr("Unsaved changes") : tr("No unsaved changes");
    const auto description = QStringLiteral("%1 — %2").arg(fullName, status);
    m_sceneTitle->setToolTip(description);
    m_sceneTitle->setAccessibleName(description);

    const auto metrics = m_sceneTitle->fontMetrics();
    const auto width = std::max(
        0,
        m_sceneTitle->contentsRect().width() - metrics.horizontalAdvance(suffix)
    );
    m_sceneTitle->setText(
        metrics.elidedText(fileName, Qt::ElideRight, width) + suffix
    );
}

bool MainWindow::eventFilter(QObject* object, QEvent* event) {
    if (object == m_sceneTitle && event->type() == QEvent::Resize) {
        updateSceneTitle();
    }
    if (object == qApp && event->type() == QEvent::Quit && isVisible()) {
        if (not close()) {
            event->ignore();
            return true;
        }
    }
    return QMainWindow::eventFilter(object, event);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (not m_fileActions->confirmClose()) {
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
    if (event->isAccepted()) {
        m_settings.setValue(workspaceLayoutKey, m_workspace->saveLayout());
    }
}

}  // namespace sl::editor
