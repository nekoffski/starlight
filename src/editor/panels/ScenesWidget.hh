#pragma once

#include <QIcon>
#include <QWidget>

#include "starlight/core/Core.hh"

class QAction;
class QPlainTextEdit;
class QPushButton;
class QTreeWidget;

namespace sl::editor {

class ProjectScenes;
class SceneDocument;
class SceneFileActions;

class ScenesWidget final : public QWidget {
   public:
    ScenesWidget(
        const ProjectScenes& scenes, const SceneDocument& document,
        SceneFileActions& actions, QIcon folderIcon, QIcon sceneIcon,
        QWidget* parent = nullptr
    );

   private:
    Str selectedPath() const;
    bool selectedFolder() const;
    void rebuildTree();
    void refreshActiveScene(bool scroll);
    void updateActions();

    const ProjectScenes& m_scenes;
    const SceneDocument& m_document;
    SceneFileActions& m_actions;
    QIcon m_folderIcon;
    QIcon m_sceneIcon;
    Opt<Str> m_displayedActive;
    QTreeWidget* m_tree;
    QPlainTextEdit* m_errors;
    QPushButton* m_createFolder;
    QAction* m_open;
    QAction* m_rename;
    QAction* m_move;
    QAction* m_delete;
};

}  // namespace sl::editor
