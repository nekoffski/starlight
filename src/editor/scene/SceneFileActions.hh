#pragma once

#include <QMessageBox>
#include <QObject>
#include <QString>

#include "SceneDocument.hh"

class QWidget;

namespace sl::editor {

class ProjectScenes;

// Shared dialog and decision flow for the File menu and scene catalog.
class SceneFileActions : public QObject {
    Q_OBJECT

   public:
    SceneFileActions(
        QWidget& parent, SceneDocument& document, const ProjectScenes& scenes
    );

    void newScene();
    void openScene();
    void openScene(const Str& path);
    void saveScene();
    void saveSceneAs();
    void createFolder(const Str& parent);
    void renameEntry(const Str& path);
    void moveEntry(const Str& path);
    void deleteEntry(const Str& path);
    void refreshScenes();
    bool confirmClose();

   private:
    static Str appendSceneExtensionIfMissing(const QString& name);
    void finishInput();
    void report(const Result<void>& result);
    QMessageBox::StandardButton showMessageBox(
        QMessageBox::Icon icon, const QString& title, const QString& text,
        QMessageBox::StandardButtons buttons,
        QMessageBox::StandardButton defaultButton
    );
    bool checkRevisionAndReport(const SceneDocumentRevision& expected);
    QString initialDirectory() const;
    Opt<SceneSaveDestination> chooseSaveDestination(
        const SceneDocumentRevision& expected
    );
    Opt<SceneTransition> confirmTransition(
        const SceneDocumentRevision& expected
    );
    bool saveRevision(const SceneDocumentRevision& expected, bool saveAs);
    void openResolvedScene(
        const Str& path, const SceneDocumentRevision& expected
    );
    Opt<Str> promptForEntryName(
        const QString& title, const QString& initial = {}
    );

    QWidget& m_parent;
    SceneDocument& m_document;
    const ProjectScenes& m_scenes;
    bool m_inProgress{};
};

}  // namespace sl::editor
