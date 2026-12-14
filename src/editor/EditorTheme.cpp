#include "EditorTheme.hh"

#include <QApplication>
#include <QColor>
#include <QPalette>

namespace sl::editor {

void applyEditorTheme(QApplication& app) {
    app.setStyle(QStringLiteral("Fusion"));
    auto palette = app.palette();
    const QColor text{0xe6e6e6};
    palette.setColor(QPalette::Window, QColor{0x303030});
    palette.setColor(QPalette::Base, QColor{0x242424});
    palette.setColor(QPalette::AlternateBase, QColor{0x2b2b2b});
    palette.setColor(QPalette::Button, QColor{0x545454});
    palette.setColor(QPalette::Mid, QColor{0x414141});
    palette.setColor(QPalette::Shadow, QColor{0x171717});
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(
        QPalette::Disabled, QPalette::ButtonText, QColor{0x909090}
    );
    palette.setColor(QPalette::Highlight, QColor{0x4772b3});
    palette.setColor(QPalette::HighlightedText, QColor{0xffffff});
    palette.setColor(QPalette::ToolTipBase, QColor{0x393939});
    palette.setColor(QPalette::ToolTipText, text);
    app.setPalette(palette);

    app.setStyleSheet(QStringLiteral(R"(
        QWidget { font-size: 13px; }
        QFrame#editorCommandBar { background: #212121; border-bottom: 1px solid #141414; }
        QLabel#sceneTitle { background: #383838; border-radius: 3px; padding: 3px 12px; }
        QToolButton#panelMenu, QPushButton#resetWorkspace, QPushButton#addEntity {
            background: transparent; border: none; padding: 3px 8px; border-radius: 3px;
        }
        QToolButton#panelMenu { padding-right: 17px; }
        QToolButton::menu-indicator { subcontrol-position: right center; }
        QToolButton#panelMenu:hover, QPushButton#resetWorkspace:hover,
        QPushButton#addEntity:hover, ads--CTitleBarButton:hover { background: #505050; }
        ads--CDockContainerWidget, ads--CDockSplitter::handle { background: #151515; }
        ads--CDockSplitter::handle:hover { background: #4772b3; }
        ads--CDockAreaTitleBar { background: #3d3d3d; border-bottom: 1px solid #191919; }
        ads--CDockWidget { background: #303030; }
        ads--CDockWidgetTab { background: #292929; padding: 4px 8px; }
        ads--CDockWidgetTab[activeTab="true"] { background: #3d3d3d; }
        ads--CTitleBarButton { border: none; border-radius: 3px; padding: 3px; }
        QToolButton#addComponent {
            background: #565656; border: 1px solid #212121; border-radius: 4px;
            padding: 3px 16px;
        }
        QToolButton#addComponent:hover { background: #686868; }
        QToolButton#addComponent:disabled { background: #393939; color: #909090; }
        QToolButton#addComponent:pressed, QPushButton#addEntity:pressed { background: #4772b3; }
        QTreeView#sceneEntities, QTreeWidget#sceneComponents { border: none; outline: 0; }
        QTreeView#sceneEntities::item { min-height: 21px; padding: 0 7px; }
        QTreeView#sceneEntities::item:hover:!selected { background: #414141; }
        QTreeView#sceneEntities::item:selected { background: #355d8c; color: white; }
        QLabel#selectedEntityName { background: #202020; border-radius: 3px; padding: 3px 8px; }
        QTreeWidget#sceneComponents { background: #303030; }
        QTreeWidget#sceneComponents::item { padding: 3px 5px; }
        QFrame#viewportControls { background: #212121; border-top: 1px solid #151515; }
        QLabel[viewportHint="true"] { color: #cecece; font-size: 11px; }
        QPlainTextEdit#editorConsole { background: #242424; color: #cdcdcd; }
        QMenu { background: #242424; border: 1px solid #161616; padding: 4px; }
        QMenu::item { padding: 4px 18px; border-radius: 3px; }
        QMenu::item:selected { background: #4772b3; color: white; }
        QMenu::item:disabled { color: #919191; }
    )"));
}

}  // namespace sl::editor
