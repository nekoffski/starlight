#include "LauncherDialog.hh"

#include <QDir>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>
#include <utility>

#include "NewProjectDialog.hh"
#include "RecentProjects.hh"

namespace sl::editor {

LauncherDialog::LauncherDialog(RecentProjects& recentProjects)
    : m_recentProjects(recentProjects), m_error(new QLabel(this)) {
    setWindowTitle(QGuiApplication::applicationDisplayName());
    // main handles quit explicitly while the launcher is the primary window.
    setAttribute(Qt::WA_QuitOnClose, false);
    resize(560, 340);

    auto* create = new QPushButton(QStringLiteral("&New Project…"), this);
    create->setObjectName(QStringLiteral("newProject"));
    create->setAutoDefault(false);
    connect(
        create, &QPushButton::clicked, this,
        &LauncherDialog::showNewProjectDialog
    );
    auto* open = new QPushButton(QStringLiteral("&Open Project…"), this);
    open->setObjectName(QStringLiteral("openProject"));
    open->setAutoDefault(false);
    connect(
        open, &QPushButton::clicked, this, &LauncherDialog::showProjectPicker
    );

    auto* actions = new QHBoxLayout;
    actions->addWidget(create);
    actions->addWidget(open);
    actions->addStretch();

    auto* recentLabel = new QLabel(QStringLiteral("Recent Projects"), this);
    auto* recentList = new QListWidget(this);
    recentList->setObjectName(QStringLiteral("recentProjects"));
    recentList->setAccessibleName(recentLabel->text());
    for (const auto& recent : m_recentProjects.entries()) {
        const auto display = QStringLiteral("%1\n%2").arg(
            recent.name, QDir::toNativeSeparators(recent.rootDirectory)
        );
        auto* item = new QListWidgetItem(display, recentList);
        item->setData(Qt::UserRole, recent.rootDirectory);
    }
    const auto openRecent = [this](const QListWidgetItem* item) {
        if (item) {
            openProject(item->data(Qt::UserRole).toString());
        }
    };
    connect(recentList, &QListWidget::itemActivated, this, openRecent);
    auto* activateRecent = new QShortcut(recentList);
    activateRecent->setKeys(
        {QKeySequence{Qt::Key_Return}, QKeySequence{Qt::Key_Enter}}
    );
    activateRecent->setContext(Qt::WidgetShortcut);
    connect(
        activateRecent, &QShortcut::activated, this,
        [recentList, openRecent] { openRecent(recentList->currentItem()); }
    );

    m_error->setObjectName(QStringLiteral("openProjectError"));
    m_error->setWordWrap(true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->hide();

    auto* content = new QVBoxLayout(this);
    content->addLayout(actions);
    content->addWidget(recentLabel);
    content->addWidget(recentList, 1);
    content->addWidget(m_error);
}

void LauncherDialog::showNewProjectDialog() {
    auto* dialog = new NewProjectDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this, dialog] {
        if (auto project = dialog->takeCreatedProject()) {
            selectProject(std::move(*project));
        }
    });
    dialog->setWindowModality(Qt::ApplicationModal);
    dialog->show();
}

void LauncherDialog::showProjectPicker() {
    auto* picker = new QFileDialog(
        this, QStringLiteral("Open Project Folder"), QDir::homePath()
    );
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setFileMode(QFileDialog::Directory);
    picker->setOption(QFileDialog::ShowDirsOnly);
    connect(
        picker, &QFileDialog::fileSelected, this, &LauncherDialog::openProject
    );
    picker->QDialog::open();
}

void LauncherDialog::openProject(const QString& rootDirectory) {
    auto project = Project::open(rootDirectory);
    if (not project) {
        m_error->setText(QString::fromStdString(project.error().message()));
        m_error->show();
        return;
    }
    selectProject(std::move(*project));
}

void LauncherDialog::selectProject(Project project) {
    m_recentProjects.recordOpened(project);
    m_selectedProject = std::move(project);
    accept();
}

Opt<Project> LauncherDialog::takeSelectedProject() {
    return std::exchange(m_selectedProject, std::nullopt);
}

}  // namespace sl::editor
