#pragma once

#include <QString>

#include "starlight/core/Error.hh"

namespace sl::editor {

class Project final {
   public:
    static Result<Project> create(
        const QString& parentDirectory, const QString& name
    );
    static Result<Project> open(const QString& rootDirectory);

    const QString& name() const { return m_name; }
    const QString& rootDirectory() const { return m_rootDirectory; }

   private:
    Project(QString rootDirectory, QString name);

    QString m_rootDirectory;
    QString m_name;
};

}  // namespace sl::editor
