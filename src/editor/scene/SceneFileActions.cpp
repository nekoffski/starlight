#include "SceneFileActions.hh"

#include <QApplication>
#include <QChar>
#include <QDialog>
#include <QFileDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QWidget>
#include <kcore/io/FileSystem.hh>

#include "project/ProjectScenes.hh"

namespace sl::editor {
namespace {

const auto sceneFilter = QStringLiteral("Scene Files (*.scene *.SCENE)");
// Native file panels can fail to appear in the macOS editor's modal flow.
constexpr auto scenePickerOptions =
    QFileDialog::DontUseNativeDialog | QFileDialog::DontResolveSymlinks;

}  // namespace

Str SceneFileActions::appendSceneExtensionIfMissing(const QString& name) {
    auto text = name.toStdString();
    const kc::Path path{text};
    if (path.filename() == path.filenameWithExtension()) {
        text += ".scene";
    }
    return text;
}

SceneFileActions::SceneFileActions(
    QWidget& parent, SceneDocument& document, const ProjectScenes& scenes
)
    : QObject(&parent),
      m_parent(parent),
      m_document(document),
      m_scenes(scenes) {
    connect(
        &m_document, &SceneDocument::settingsWriteFailed, this,
        [this](const QString& message) {
            this->showMessageBox(
                QMessageBox::Warning, tr("Project Settings"), message,
                QMessageBox::Ok, QMessageBox::Ok
            );
        }
    );
}

void SceneFileActions::finishInput() {
    auto* focused = QApplication::focusWidget();
    if (focused && (focused == &m_parent || m_parent.isAncestorOf(focused))) {
        focused->clearFocus();
    }
}

void SceneFileActions::report(const Result<void>& result) {
    if (not result) {
        showMessageBox(
            QMessageBox::Warning, tr("Scene Operation"),
            QString::fromStdString(result.error().message()), QMessageBox::Ok,
            QMessageBox::Ok
        );
    }
}

QMessageBox::StandardButton SceneFileActions::showMessageBox(
    QMessageBox::Icon icon, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons,
    QMessageBox::StandardButton defaultButton
) {
    QMessageBox prompt(icon, title, text, buttons, &m_parent);
    prompt.setTextFormat(Qt::PlainText);
    prompt.setDefaultButton(defaultButton);
    return static_cast<QMessageBox::StandardButton>(prompt.exec());
}

bool SceneFileActions::checkRevisionAndReport(
    const SceneDocumentRevision& expected
) {
    if (m_document.revision() == expected) {
        return true;
    }
    report(
        Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "The active scene changed during the operation"
        )
    );
    return false;
}

QString SceneFileActions::initialDirectory() const {
    const auto& active = m_document.activeScene();
    const auto folder =
        active ? kc::Path::join(m_scenes.projectRoot(), *active).parent()
               : kc::Path::join(m_scenes.projectRoot(), "scenes");
    return QString::fromStdString(folder.str());
}

Opt<SceneSaveDestination> SceneFileActions::chooseSaveDestination(
    const SceneDocumentRevision& expected
) {
    QFileDialog dialog(&m_parent);
    dialog.setOptions(scenePickerOptions | QFileDialog::DontConfirmOverwrite);
    dialog.setWindowTitle(tr("Save Scene As"));
    dialog.setDirectory(initialDirectory());
    dialog.setNameFilter(sceneFilter);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setDefaultSuffix(QStringLiteral("scene"));
    if (expected.activePath) {
        dialog.selectFile(
            QString::fromStdString(
                kc::Path{*expected.activePath}.filenameWithExtension()
            )
        );
    } else {
        dialog.selectFile(QStringLiteral("Untitled.scene"));
    }
    if (dialog.exec() != QDialog::Accepted ||
        not checkRevisionAndReport(expected)) {
        return {};
    }

    const auto absolute =
        appendSceneExtensionIfMissing(dialog.selectedFiles().front());
    const auto relative = m_scenes.relativePath(absolute);
    if (not relative) {
        report(Error::unexpected(relative.error()));
        return {};
    }
    const auto path = m_scenes.resolveSaveDestination(*relative);
    if (not path) {
        report(Error::unexpected(path.error()));
        return {};
    }
    const auto exists = m_scenes.sceneFileExists(path->relative);
    if (not exists) {
        report(Error::unexpected(exists.error()));
        return {};
    }

    auto mode = SceneWriteMode::createNew;
    if (*exists) {
        const auto answer = showMessageBox(
            QMessageBox::Question, tr("Replace Scene?"),
            tr("Replace the existing scene '%1'?")
                .arg(QString::fromStdString(path->relative)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No
        );
        if (answer != QMessageBox::Yes ||
            not checkRevisionAndReport(expected)) {
            return {};
        }
        mode = SceneWriteMode::replace;
    }
    return SceneSaveDestination{path->relative, mode};
}

bool SceneFileActions::saveRevision(
    const SceneDocumentRevision& expected, bool saveAs
) {
    Result<void> result;
    if (saveAs || not expected.activePath) {
        const auto destination = chooseSaveDestination(expected);
        if (not destination) {
            return false;
        }
        result = m_document.saveAs(expected, *destination);
    } else {
        result = m_document.save(expected);
    }
    report(result);
    return result.has_value();
}

Opt<SceneTransition> SceneFileActions::confirmTransition(
    const SceneDocumentRevision& expected
) {
    if (not checkRevisionAndReport(expected)) {
        return {};
    }
    if (not m_document.isDirty()) {
        return SceneTransition{expected};
    }

    const auto decision = showMessageBox(
        QMessageBox::Warning, tr("Unsaved Scene"),
        tr("Save changes to the current scene before continuing?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save
    );
    if (decision == QMessageBox::Cancel ||
        not checkRevisionAndReport(expected)) {
        return {};
    }
    if (decision == QMessageBox::Discard) {
        return SceneTransition{expected, UnsavedChanges::discard};
    }
    if (decision != QMessageBox::Save || not saveRevision(expected, false)) {
        return {};
    }

    const auto saved = m_document.revision();
    if (saved.sceneRevision != expected.sceneRevision || m_document.isDirty()) {
        report(
            Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "The scene changed after it was saved"
            )
        );
        return {};
    }
    return SceneTransition{saved};
}

void SceneFileActions::newScene() {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    if (const auto decision = confirmTransition(m_document.revision())) {
        report(m_document.newScene(*decision));
    }
}

void SceneFileActions::openResolvedScene(
    const Str& path, const SceneDocumentRevision& expected
) {
    const auto file = m_scenes.resolveSceneFile(path);
    if (not file) {
        report(Error::unexpected(file.error()));
        return;
    }
    if (const auto decision = confirmTransition(expected)) {
        report(m_document.openScene(file->relative, *decision));
    }
}

void SceneFileActions::openScene() {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    const auto expected = m_document.revision();
    const auto absolute = QFileDialog::getOpenFileName(
        &m_parent, tr("Open Scene"), initialDirectory(), sceneFilter, nullptr,
        scenePickerOptions
    );
    if (absolute.isEmpty() || not checkRevisionAndReport(expected)) {
        return;
    }
    const auto path = m_scenes.relativePath(absolute.toStdString());
    if (not path) {
        report(Error::unexpected(path.error()));
        return;
    }
    openResolvedScene(*path, expected);
}

void SceneFileActions::openScene(const Str& path) {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    openResolvedScene(path, m_document.revision());
}

void SceneFileActions::saveScene() {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    saveRevision(m_document.revision(), false);
}

void SceneFileActions::saveSceneAs() {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    saveRevision(m_document.revision(), true);
}

Opt<Str> SceneFileActions::promptForEntryName(
    const QString& title, const QString& initial
) {
    bool accepted = false;
    const auto name = QInputDialog::getText(
        &m_parent, title, tr("Name"), QLineEdit::Normal, initial, &accepted
    );
    if (not accepted) {
        return {};
    }
    const bool invalidName = name.isEmpty() || name == "." || name == ".." ||
                             name.contains(u'/') || name.contains(u'\\') ||
                             name.contains(QChar::Null);
    if (invalidName) {
        report(
            Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Enter a single file or folder name"
            )
        );
        return {};
    }
    return name.toStdString();
}

void SceneFileActions::createFolder(const Str& parent) {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    if (const auto name = promptForEntryName(tr("New Folder"))) {
        report(m_document.createFolder(kc::Path::join(parent, *name).str()));
    }
}

void SceneFileActions::renameEntry(const Str& path) {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    const auto entry = m_scenes.entry(path);
    if (not entry) {
        report(Error::unexpected(entry.error()));
        return;
    }
    const auto leaf = entry->path.absolute.filenameWithExtension();
    if (const auto name = promptForEntryName(
            tr("Rename Scene Entry"), QString::fromStdString(leaf)
        )) {
        const auto destination =
            entry->isFolder
                ? *name
                : appendSceneExtensionIfMissing(QString::fromStdString(*name));
        report(m_document.moveEntry(
            entry->path.relative,
            kc::Path::join(kc::Path{entry->path.relative}.parent(), destination)
                .str()
        ));
    }
}

void SceneFileActions::moveEntry(const Str& path) {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    const auto entry = m_scenes.entry(path);
    if (not entry) {
        report(Error::unexpected(entry.error()));
        return;
    }
    const auto folder = QFileDialog::getExistingDirectory(
        &m_parent, tr("Move Scene Entry"),
        QString::fromStdString(entry->path.absolute.parent().str()),
        QFileDialog::ShowDirsOnly | scenePickerOptions
    );
    if (folder.isEmpty()) {
        return;
    }
    const auto relative = m_scenes.relativePath(folder.toStdString());
    if (not relative) {
        report(Error::unexpected(relative.error()));
        return;
    }
    report(m_document.moveEntry(
        entry->path.relative,
        kc::Path::join(*relative, entry->path.absolute.filenameWithExtension())
            .str()
    ));
}

void SceneFileActions::deleteEntry(const Str& path) {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    const auto expected = m_document.revision();
    const auto entry = m_scenes.entry(path);
    if (not entry) {
        report(Error::unexpected(entry.error()));
        return;
    }
    const auto name = QString::fromStdString(entry->path.relative);
    const auto text = entry->isFolder
                          ? tr("Permanently delete '%1' and all its contents, "
                               "including non-scene files?")
                                .arg(name)
                          : tr("Permanently delete '%1'?").arg(name);
    if (showMessageBox(
            QMessageBox::Question, tr("Delete Scene Entry?"), text,
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel
        ) != QMessageBox::Yes ||
        not checkRevisionAndReport(expected)) {
        return;
    }

    const auto contains = m_document.containsActiveScene(entry->path.relative);
    if (not contains) {
        report(Error::unexpected(contains.error()));
        return;
    }
    SceneRemovalDecision decision = UnsavedChanges::requireClean;
    if (*contains && m_document.isDirty()) {
        QMessageBox prompt(
            QMessageBox::Warning, tr("Unsaved Scene"),
            tr("The active scene will be deleted. Save a copy outside the "
               "deletion target?"),
            QMessageBox::Discard | QMessageBox::Cancel, &m_parent
        );
        auto* saveAs =
            prompt.addButton(tr("Save As…"), QMessageBox::AcceptRole);
        prompt.setDefaultButton(saveAs);
        prompt.exec();
        if (not checkRevisionAndReport(expected)) {
            return;
        }
        if (prompt.clickedButton() == saveAs) {
            const auto destination = chooseSaveDestination(expected);
            if (not destination) {
                return;
            }
            decision = *destination;
        } else if (
            prompt.standardButton(prompt.clickedButton()) ==
            QMessageBox::Discard
        ) {
            decision = UnsavedChanges::discard;
        } else {
            return;
        }
    }
    report(m_document.removeEntry(*entry, expected, decision));
}

void SceneFileActions::refreshScenes() {
    if (m_inProgress) {
        return;
    }
    const QScopedValueRollback command(m_inProgress, true);
    report(m_document.refreshScenes());
}

bool SceneFileActions::confirmClose() {
    if (m_inProgress) {
        return false;
    }
    const QScopedValueRollback command(m_inProgress, true);
    finishInput();
    const auto before = m_document.revision();
    const auto available =
        m_document.canClose({before, UnsavedChanges::discard});
    if (not available) {
        report(available);
        return false;
    }
    const auto decision = confirmTransition(before);
    if (not decision) {
        return false;
    }
    auto valid = m_document.canClose(*decision);
    if (valid) {
        m_document.syncSettings();
        valid = m_document.canClose(*decision);
    }
    report(valid);
    return valid.has_value();
}

}  // namespace sl::editor
