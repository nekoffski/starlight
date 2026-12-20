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
const auto settingsKey = QStringLiteral("settings");
const auto activeSceneKey = QStringLiteral("activeScene");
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

}  // namespace

Result<void> Project::writeProjectFile(
    const QString& path, const QJsonObject& metadata
) {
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

Result<QJsonObject> Project::readProjectFile(const QString& path) {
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
    const auto name = metadata.value(nameKey).toString().trimmed();
    if (version != projectVersion || name.isEmpty()) {
        return Error::unexpected(
            kc::ErrorCode::invalidConfig, "Invalid project file '{}'.", pathText
        );
    }
    return metadata;
}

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
    const auto written = writeProjectFile(
        root.filePath(projectFileName),
        QJsonObject{{versionKey, projectVersion}, {nameKey, projectName}}
    );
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
    const auto metadata = readProjectFile(path);
    if (not metadata) {
        return Error::unexpected(metadata.error());
    }

    Project project{
        std::move(*root), metadata->value(nameKey).toString().trimmed()
    };
    const auto settings = metadata->value(settingsKey);
    const auto activeScene = settings.toObject().value(activeSceneKey);
    if (not settings.isUndefined() && not settings.isObject()) {
        project.m_settingsReadError = Error{
            kc::ErrorCode::invalidConfig, "Project settings must be an object"
        };
    } else if (not activeScene.isUndefined()) {
        if (not activeScene.isString() ||
            activeScene.toString().contains(QChar::Null)) {
            project.m_settingsReadError = Error{
                kc::ErrorCode::invalidConfig,
                "Project activeScene setting must be a scene path"
            };
        } else if (not activeScene.toString().isEmpty()) {
            project.m_settings.activeScene =
                activeScene.toString().toStdString();
        }
    }
    return project;
}

Result<void> Project::setActiveScene(Opt<Str> path) {
    if (path && path->empty()) {
        path.reset();
    }
    const auto metadataPath = QDir{m_rootDirectory}.filePath(projectFileName);
    auto metadata = readProjectFile(metadataPath);
    if (not metadata) {
        return Error::unexpected(metadata.error());
    }

    auto settings = metadata->value(settingsKey).toObject();
    if (path) {
        settings.insert(activeSceneKey, QString::fromStdString(*path));
    } else {
        settings.remove(activeSceneKey);
    }
    metadata->insert(settingsKey, settings);
    const auto written = writeProjectFile(metadataPath, *metadata);
    if (not written) {
        return written;
    }

    m_settings.activeScene = std::move(path);
    m_settingsReadError.reset();
    return {};
}

}  // namespace sl::editor
