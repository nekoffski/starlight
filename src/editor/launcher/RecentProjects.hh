#pragma once

#include <QString>
#include <vector>

class QSettings;

namespace sl::editor {

class Project;

struct RecentProject {
    QString name;
    QString rootDirectory;
};

class RecentProjects final {
   public:
    explicit RecentProjects(QSettings& settings);

    std::vector<RecentProject> entries() const;
    void recordOpened(const Project& project);

   private:
    QSettings& m_settings;
};

}  // namespace sl::editor
