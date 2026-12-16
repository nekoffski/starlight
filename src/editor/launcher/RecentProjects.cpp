#include "RecentProjects.hh"

#include <QDebug>
#include <QSettings>
#include <QVariant>
#include <utility>

#include "project/Project.hh"

namespace sl::editor {
namespace {

const auto recentProjectsKey = QStringLiteral("launcher/recentProjects");
const auto nameKey = QStringLiteral("name");
const auto rootDirectoryKey = QStringLiteral("rootDirectory");

}  // namespace

RecentProjects::RecentProjects(QSettings& settings) : m_settings(settings) {}

std::vector<RecentProject> RecentProjects::entries() const {
    const auto records = m_settings.value(recentProjectsKey).toList();
    std::vector<RecentProject> projects;
    for (const auto& record : records) {
        const auto fields = record.toMap();
        auto name = fields.value(nameKey).toString();
        auto root = fields.value(rootDirectoryKey).toString();
        if (not name.isEmpty() && not root.isEmpty()) {
            projects.push_back({std::move(name), std::move(root)});
        }
    }
    return projects;
}

void RecentProjects::recordOpened(const Project& project) {
    m_settings.sync();
    QVariantList records{QVariantMap{
        {nameKey, project.name()}, {rootDirectoryKey, project.rootDirectory()}
    }};
    for (const auto& recent : entries()) {
        if (recent.rootDirectory != project.rootDirectory()) {
            records.append(
                QVariantMap{
                    {nameKey, recent.name},
                    {rootDirectoryKey, recent.rootDirectory}
                }
            );
        }
    }
    m_settings.setValue(recentProjectsKey, records);
    m_settings.sync();
    if (m_settings.status() != QSettings::NoError) {
        qWarning() << "Could not save recent projects to"
                   << m_settings.fileName();
    }
}

}  // namespace sl::editor
