#include "Project.hh"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringList>
#include <ranges>
#include <utility>

namespace sl::editor {
namespace {

const auto projectFileName = QStringLiteral("project.starlight");
const auto versionKey = QStringLiteral("version");
const auto nameKey = QStringLiteral("name");
constexpr int projectVersion = 1;

Result<QString> canonicalDirectory(const QString& path) {
    const QFileInfo directory{path};
    if (path.isEmpty() || path.contains(QChar::Null) ||
        not directory.isNativePath()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Choose a local project folder."
        );
    }
    const auto canonicalPath = directory.canonicalFilePath();
    if (canonicalPath.isEmpty() || not directory.isDir()) {
        return Error::unexpected(
            kc::ErrorCode::fileNotFound, "Could not find folder '{}'.",
            path.toStdString()
        );
    }
    return canonicalPath;
}

Result<void> writeProjectFile(const QString& path, const QString& name) {
    const QJsonObject metadata{{versionKey, projectVersion}, {nameKey, name}};
    const auto bytes = QJsonDocument{metadata}.toJson();
    QSaveFile file{path};
    if (not file.open(QIODevice::WriteOnly) ||
        file.write(bytes) != bytes.size() || not file.commit()) {
        return Error::unexpected(
            kc::ErrorCode::fileSystemError, "Could not write '{}'. {}",
            path.toStdString(), file.errorString().toStdString()
        );
    }
    return {};
}

}  // namespace

Project::Project(QString rootDirectory, QString name)
    : m_rootDirectory(std::move(rootDirectory)), m_name(std::move(name)) {}

Result<Project> Project::create(
    const QString& parentDirectory, const QString& name
) {
    auto projectName = name.trimmed();
    const bool isFolderName =
        not projectName.isEmpty() && projectName != QStringLiteral(".") &&
        projectName != QStringLiteral("..") && not projectName.contains(u'/') &&
        not projectName.contains(u'\\') &&
        not projectName.contains(QChar::Null);
    if (not isFolderName) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Enter a project name that can be used as a single folder name."
        );
    }
    const auto parentPath = canonicalDirectory(parentDirectory);
    if (not parentPath) {
        return Error::unexpected(parentPath.error());
    }
    const QDir parent{*parentPath};
    const QDir root{parent.filePath(projectName)};
    if (not parent.mkdir(projectName)) {
        const QFileInfo destination{root.path()};
        const auto message = destination.exists() || destination.isSymLink()
                                 ? "The destination '{}' is already in use."
                                 : "Could not create project folder '{}'.";
        return Error::unexpected(
            kc::ErrorCode::fileSystemError, message, root.path().toStdString()
        );
    }

    QStringList created;
    const auto failCreation = [&](const Error& error) -> Result<Project> {
        for (const auto& directory : created | std::views::reverse) {
            root.rmdir(directory);
        }
        if (not parent.rmdir(projectName)) {
            return Error::unexpected(
                error.code(), "{} Could not remove the incomplete folder '{}'.",
                error.message(), root.path().toStdString()
            );
        }
        return Error::unexpected(error);
    };

    const QStringList directories{
        QStringLiteral("assets"), QStringLiteral("scenes"),
        QStringLiteral("resources")
    };
    for (const auto& directory : directories) {
        if (not root.mkdir(directory)) {
            return failCreation(
                Error{
                    kc::ErrorCode::fileSystemError,
                    "Could not create folder '{}'.",
                    root.filePath(directory).toStdString()
                }
            );
        }
        created.append(directory);
    }
    auto canonicalRoot = canonicalDirectory(root.path());
    if (not canonicalRoot) {
        return failCreation(canonicalRoot.error());
    }
    // The marker makes the project visible to open only after setup succeeds.
    const auto written =
        writeProjectFile(root.filePath(projectFileName), projectName);
    if (not written) {
        return failCreation(written.error());
    }
    return Project{std::move(*canonicalRoot), std::move(projectName)};
}

Result<Project> Project::open(const QString& rootDirectory) {
    auto root = canonicalDirectory(rootDirectory);
    if (not root) {
        return Error::unexpected(root.error());
    }
    const auto path = QDir{*root}.filePath(projectFileName);
    const auto pathText = path.toStdString();
    const QFileInfo info{path};
    if (not info.exists() && not info.isSymLink()) {
        return Error::unexpected(
            kc::ErrorCode::fileNotFound, "Could not find project file '{}'.",
            pathText
        );
    }
    if (not info.isFile() || info.isSymLink()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Project file '{}' must be a regular file in the project folder.",
            pathText
        );
    }
    QFile file{path};
    if (not file.open(QIODevice::ReadOnly)) {
        return Error::unexpected(
            kc::ErrorCode::fileSystemError, "Could not read '{}'. {}", pathText,
            file.errorString().toStdString()
        );
    }
    const auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        return Error::unexpected(
            kc::ErrorCode::fileSystemError, "Could not read '{}'. {}", pathText,
            file.errorString().toStdString()
        );
    }
    const auto metadata = QJsonDocument::fromJson(bytes).object();
    const auto version = metadata.value(versionKey).toInteger();
    if (version > 0 && version != projectVersion) {
        return Error::unexpected(
            kc::ErrorCode::invalidConfig,
            "Project file '{}' uses unsupported version {}.", pathText, version
        );
    }
    auto name = metadata.value(nameKey).toString().trimmed();
    if (version != projectVersion || name.isEmpty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidConfig, "Invalid project file '{}'.", pathText
        );
    }
    return Project{std::move(*root), std::move(name)};
}

}  // namespace sl::editor
