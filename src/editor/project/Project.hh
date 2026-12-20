#pragma once

#include <QString>

#include "starlight/core/Error.hh"

class QJsonObject;

namespace sl::editor {

struct ProjectSettings {
    Opt<Str> activeScene;
};

class Project final {
   public:
    static Result<Project> create(
        const QString& parentDirectory, const QString& name
    );
    static Result<Project> open(const QString& rootDirectory);

    const QString& name() const { return m_name; }
    const QString& rootDirectory() const { return m_rootDirectory; }
    const ProjectSettings& settings() const { return m_settings; }
    const Opt<Error>& settingsReadError() const { return m_settingsReadError; }
    Result<void> setActiveScene(Opt<Str> path);

   private:
    Project(QString rootDirectory, QString name);

    static Result<QJsonObject> readProjectFile(const QString& path);
    static Result<void> writeProjectFile(
        const QString& path, const QJsonObject& metadata
    );

    QString m_rootDirectory;
    QString m_name;
    ProjectSettings m_settings;
    Opt<Error> m_settingsReadError;
};

}  // namespace sl::editor
