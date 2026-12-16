#pragma once

#include <QDialog>

#include "project/Project.hh"

class QLabel;

namespace sl::editor {

class RecentProjects;

class LauncherDialog final : public QDialog {
   public:
    explicit LauncherDialog(RecentProjects& recentProjects);

    Opt<Project> takeSelectedProject();

   private:
    void showNewProjectDialog();
    void showProjectPicker();
    void openProject(const QString& rootDirectory);
    void selectProject(Project project);

    RecentProjects& m_recentProjects;
    QLabel* m_error;
    Opt<Project> m_selectedProject;
};

}  // namespace sl::editor
