#include "launcher/LauncherDialog.hh"

#include <gtest/gtest.h>

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>

#include "launcher/RecentProjects.hh"

namespace sl::editor {
namespace {

class LauncherDialogTest : public testing::Test {
   protected:
    void SetUp() override { ASSERT_TRUE(m_directory.isValid()); }

    QTemporaryDir m_directory;
    QSettings m_settings{
        m_directory.filePath(QStringLiteral("editor.ini")), QSettings::IniFormat
    };
    RecentProjects m_recents{m_settings};
};

TEST_F(LauncherDialogTest, CorrectsACreateErrorAndOpensTheNewProject) {
    LauncherDialog launcher{m_recents};
    launcher.show();
    auto* newProject =
        launcher.findChild<QPushButton*>(QStringLiteral("newProject"));
    ASSERT_NE(newProject, nullptr);
    newProject->click();
    auto* create =
        launcher.findChild<QPushButton*>(QStringLiteral("createProject"));
    auto* name = launcher.findChild<QLineEdit*>(QStringLiteral("projectName"));
    auto* location =
        launcher.findChild<QLineEdit*>(QStringLiteral("projectLocation"));
    auto* browse = launcher.findChild<QPushButton*>(
        QStringLiteral("browseProjectLocation")
    );
    ASSERT_NE(create, nullptr);
    ASSERT_NE(name, nullptr);
    ASSERT_NE(location, nullptr);
    ASSERT_NE(browse, nullptr);

    browse->click();
    auto* picker = name->window()->findChild<QFileDialog*>();
    ASSERT_NE(picker, nullptr);
    ASSERT_TRUE(picker->isVisible());
    picker->setDirectory(m_directory.path());
    ASSERT_TRUE(QMetaObject::invokeMethod(picker, "accept"));
    EXPECT_EQ(
        QDir{location->text()}.canonicalPath(),
        QDir{m_directory.path()}.canonicalPath()
    );

    const auto occupied = QStringLiteral("Occupied");
    ASSERT_TRUE(QDir{m_directory.path()}.mkdir(occupied));
    name->setText(occupied);
    create->click();
    auto* error =
        launcher.findChild<QLabel*>(QStringLiteral("createProjectError"));
    ASSERT_NE(error, nullptr);
    EXPECT_TRUE(error->isVisible());
    EXPECT_FALSE(launcher.takeSelectedProject());
    EXPECT_TRUE(m_recents.entries().empty());

    name->setText(QStringLiteral("New World"));
    create->click();
    ASSERT_EQ(launcher.result(), QDialog::Accepted);
    const auto project = launcher.takeSelectedProject();
    ASSERT_TRUE(project);
    EXPECT_EQ(project->name(), QStringLiteral("New World"));
    ASSERT_TRUE(Project::open(project->rootDirectory()));
    const auto recents = m_recents.entries();
    ASSERT_EQ(recents.size(), 1u);
    EXPECT_EQ(recents.front().rootDirectory, project->rootDirectory());
}

TEST_F(LauncherDialogTest, UsesTheFolderPickerAfterARecentProjectMoves) {
    const auto created =
        Project::create(m_directory.path(), QStringLiteral("Demo"));
    ASSERT_TRUE(created) << created.error().message();
    m_recents.recordOpened(*created);
    const auto moved = m_directory.filePath(QStringLiteral("Moved"));
    ASSERT_TRUE(QDir{}.rename(created->rootDirectory(), moved));

    LauncherDialog launcher{m_recents};
    launcher.show();
    auto* recent =
        launcher.findChild<QListWidget*>(QStringLiteral("recentProjects"));
    ASSERT_NE(recent, nullptr);
    ASSERT_EQ(recent->count(), 1);
    recent->setCurrentRow(0);
    recent->setFocus();
    QApplication::processEvents();
    QKeyEvent activate{QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier};
    QApplication::sendEvent(recent, &activate);
    auto* error =
        launcher.findChild<QLabel*>(QStringLiteral("openProjectError"));
    ASSERT_NE(error, nullptr);
    EXPECT_TRUE(error->isVisible());
    EXPECT_TRUE(launcher.isVisible());
    EXPECT_FALSE(launcher.takeSelectedProject());

    auto* open =
        launcher.findChild<QPushButton*>(QStringLiteral("openProject"));
    ASSERT_NE(open, nullptr);
    open->click();
    auto* picker = launcher.findChild<QFileDialog*>();
    ASSERT_NE(picker, nullptr);
    picker->setDirectory(moved);
    ASSERT_TRUE(QMetaObject::invokeMethod(picker, "accept"));
    ASSERT_EQ(launcher.result(), QDialog::Accepted);
    const auto project = launcher.takeSelectedProject();
    ASSERT_TRUE(project);
    EXPECT_EQ(project->rootDirectory(), QDir{moved}.canonicalPath());
    EXPECT_EQ(project->name(), created->name());
}

TEST_F(LauncherDialogTest, CancellingAProjectActionReturnsToTheLauncher) {
    LauncherDialog launcher{m_recents};
    launcher.show();
    auto* open =
        launcher.findChild<QPushButton*>(QStringLiteral("openProject"));
    ASSERT_NE(open, nullptr);
    open->click();
    auto* picker = launcher.findChild<QFileDialog*>();
    ASSERT_NE(picker, nullptr);
    picker->reject();
    EXPECT_TRUE(launcher.isVisible());
    EXPECT_FALSE(launcher.takeSelectedProject());

    auto* create =
        launcher.findChild<QPushButton*>(QStringLiteral("newProject"));
    ASSERT_NE(create, nullptr);
    create->click();
    auto* name = launcher.findChild<QLineEdit*>(QStringLiteral("projectName"));
    ASSERT_NE(name, nullptr);
    auto* form = qobject_cast<QDialog*>(name->window());
    ASSERT_NE(form, nullptr);
    auto* browse =
        form->findChild<QPushButton*>(QStringLiteral("browseProjectLocation"));
    ASSERT_NE(browse, nullptr);
    browse->click();
    auto* parentPicker = form->findChild<QFileDialog*>();
    ASSERT_NE(parentPicker, nullptr);
    parentPicker->reject();
    EXPECT_TRUE(form->isVisible());
    form->reject();
    EXPECT_TRUE(launcher.isVisible());
    EXPECT_FALSE(launcher.takeSelectedProject());
    EXPECT_TRUE(m_recents.entries().empty());
}

}  // namespace
}  // namespace sl::editor
