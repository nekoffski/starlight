#include "EditorTheme.hh"

#include <QApplication>
#include <QColor>
#include <QPalette>

namespace sl::editor {

void applyEditorTheme(QApplication& app) {
    app.setStyle(QStringLiteral("Fusion"));
    auto palette = app.palette();
    const QColor text{0xe6e6e6};
    palette.setColor(QPalette::Window, QColor{0x2b2b2b});
    palette.setColor(QPalette::Base, QColor{0x212121});
    palette.setColor(QPalette::AlternateBase, QColor{0x272727});
    palette.setColor(QPalette::Button, QColor{0x494949});
    palette.setColor(QPalette::Mid, QColor{0x393939});
    palette.setColor(QPalette::Shadow, QColor{0x171717});
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(
        QPalette::Disabled, QPalette::ButtonText, QColor{0x909090}
    );
    palette.setColor(QPalette::Highlight, QColor{0x365f91});
    palette.setColor(QPalette::HighlightedText, QColor{0xffffff});
    palette.setColor(QPalette::ToolTipBase, QColor{0x393939});
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::PlaceholderText, QColor{0xbdbdbd});
    palette.setColor(QPalette::Disabled, QPalette::Text, QColor{0x909090});
    palette.setColor(
        QPalette::Disabled, QPalette::WindowText, QColor{0x909090}
    );
    app.setPalette(palette);

    app.setStyleSheet(QStringLiteral(R"(
        QWidget { font-size: 13px; }
        QPlainTextEdit#assetErrors, QPlainTextEdit#sceneErrors, QLabel[editorError="true"], QLabel#openProjectError, QLabel#createProjectError { color: #ff998c; }
        QLabel#recentHeading { font-size: 16px; font-weight: 600; }
        QLabel#emptyProjects { background: palette(base); color: palette(placeholder-text); }
        QListWidget#recentProjects, QLineEdit#projectName, QLineEdit#projectLocation {
            background: palette(base); border: 1px solid palette(shadow); border-radius: 3px;
        }
        QListWidget#recentProjects::item { border-bottom: 1px solid palette(window); }
        QListWidget#recentProjects::item:hover:!selected { background: palette(mid); }
        QListWidget#recentProjects::item:selected { background: palette(highlight); }
        QLineEdit#projectName, QLineEdit#projectLocation { padding: 5px 8px; }
        QPushButton#newProject, QPushButton#openProject, QPushButton#browseProjectLocation,
        QDialogButtonBox#projectActions QPushButton, QDialogButtonBox#modelPickerActions QPushButton {
            background: palette(button); border: 1px solid transparent; padding: 5px 12px; border-radius: 3px;
        }
        QPushButton#newProject:hover, QPushButton#openProject:hover, QPushButton#browseProjectLocation:hover,
        QDialogButtonBox#projectActions QPushButton:hover, QDialogButtonBox#modelPickerActions QPushButton:hover { background: #595959; }
        QDialogButtonBox#projectActions QPushButton:default, QDialogButtonBox#modelPickerActions QPushButton:default,
        QPushButton#newProject:pressed, QPushButton#openProject:pressed, QPushButton#browseProjectLocation:pressed,
        QDialogButtonBox#projectActions QPushButton:pressed, QDialogButtonBox#modelPickerActions QPushButton:pressed { background: palette(highlight); color: palette(highlighted-text); }
        QFrame#editorCommandBar { background: palette(base); border-bottom: 1px solid palette(shadow); }
        QLabel#sceneTitle { font-weight: 600; }
        QLabel#entityCount { color: palette(placeholder-text); }
        QToolButton#panelMenu, QPushButton#resetWorkspace, QPushButton#addEntity, QWidget#assetsPanel QPushButton, QWidget#scenesPanel QPushButton {
            background: transparent; border: 1px solid transparent; padding: 3px 8px; border-radius: 3px;
        }
        QToolButton#panelMenu { padding-right: 17px; }
        QPushButton#addEntity, QWidget#assetsPanel QPushButton, QWidget#scenesPanel QPushButton { background: palette(button); }
        QToolButton::menu-indicator { subcontrol-position: right center; }
        QToolButton#panelMenu:hover, QPushButton#resetWorkspace:hover,
        ads--CTitleBarButton:hover { background: palette(button); }
        ads--CDockContainerWidget, ads--CDockSplitter::handle { background: palette(shadow); }
        ads--CDockSplitter::handle:hover { background: palette(highlight); }
        ads--CDockAreaTitleBar { background: palette(mid); border-bottom: 1px solid palette(shadow); }
        ads--CDockWidget { background: palette(window); }
        ads--CDockWidgetTab { background: palette(base); padding: 3px 8px; border-bottom: 1px solid palette(shadow); }
        ads--CDockWidgetTab QLabel { color: palette(placeholder-text); }
        ads--CDockWidgetTab[activeTab="true"] QLabel { font-weight: 600; color: palette(text); }
        ads--CDockWidgetTab[activeTab="true"] { background: palette(mid); }
        ads--CTitleBarButton { border: none; border-radius: 3px; padding: 3px; }
        QToolButton#addComponent {
            background: palette(button); border: 1px solid palette(base); border-radius: 3px;
            padding: 3px 16px;
        }
        QWidget#assetsPanel QPushButton:hover, QWidget#scenesPanel QPushButton:hover, QPushButton#addEntity:hover, QToolButton#addComponent:hover { background: #595959; }
        QToolButton#addComponent:disabled, QWidget#scenesPanel QPushButton:disabled { background: palette(mid); color: #909090; }
        QToolButton#panelMenu:pressed, QPushButton#resetWorkspace:pressed,
        QToolButton#addComponent:pressed, QWidget#assetsPanel QPushButton:pressed, QWidget#scenesPanel QPushButton:pressed, QPushButton#addEntity:pressed { background: palette(highlight); }
        QTreeWidget#modelChoices, QTreeWidget#assetTree, QTreeWidget#sceneTree, QTreeView#sceneEntities, QTreeWidget#sceneComponents { border: 1px solid transparent; }
        QTreeWidget#modelChoices::item, QTreeWidget#assetTree::item, QTreeWidget#sceneTree::item, QTreeView#sceneEntities::item { min-height: 22px; padding: 0 8px; }
        QTreeWidget#modelChoices::item:hover:!selected, QTreeWidget#assetTree::item:hover:!selected, QTreeWidget#sceneTree::item:hover:!selected, QTreeView#sceneEntities::item:hover:!selected { background: palette(mid); }
        QTreeWidget#modelChoices::item:selected, QTreeWidget#assetTree::item:selected, QTreeWidget#sceneTree::item:selected, QTreeView#sceneEntities::item:selected { background: palette(highlight); color: palette(highlighted-text); }
        QLabel#selectedEntityName { font-weight: 600; padding: 4px 0; }
        QTreeWidget#sceneComponents { background: palette(window); }
        QTreeWidget#sceneComponents::item { padding: 4px; }
        QLineEdit[numericField="true"] { background: palette(base); border: 1px solid palette(shadow); border-radius: 3px; padding: 3px 4px; }
        QToolButton[transformAction="true"] { border: 1px solid transparent; border-radius: 3px; padding: 2px; }
        QToolButton[transformAction="true"]:hover { background: palette(mid); }
        QToolButton[transformAction="true"]:checked { background: palette(highlight); }
        QToolButton[transformAction="true"]:focus { border: 1px solid #82b4ef; }
        QLineEdit[numericField="true"]:focus { border: 1px solid #82b4ef; }
        QPushButton#pointColor { background: palette(button); border: 1px solid palette(shadow); border-radius: 3px; }
        QCheckBox#castsShadows, QWidget#renderSettingsPanel QCheckBox { border: 1px solid transparent; }
        QWidget#renderSettingsPanel QToolButton[renderSection="true"] {
            background: palette(mid); border: 1px solid transparent; padding: 3px 8px;
            font-weight: 600; text-align: left;
        }
        QWidget#renderSettingsPanel QToolButton[renderSection="true"]:hover { background: palette(button); }
        QWidget#renderSettingsPanel QLabel[renderProperty="true"], QLabel#renderSettingsWarning { color: palette(placeholder-text); }
        QWidget#renderSettingsPanel QLabel[renderProperty="true"]:disabled { color: #909090; }
        QWidget#renderSettingsPanel QComboBox {
            background: palette(base); border: 1px solid palette(shadow); border-radius: 3px;
            padding: 3px 4px;
        }
        QWidget#renderSettingsPanel QComboBox:disabled, QWidget#renderSettingsPanel QLineEdit:disabled { color: #909090; }
        QWidget#renderSettingsPanel QComboBox:focus, QWidget#renderSettingsPanel QCheckBox:focus,
        QWidget#renderSettingsPanel QToolButton[renderSection="true"]:focus { border: 1px solid #82b4ef; }
        QPushButton#pointColor:focus, QCheckBox#castsShadows:focus { border: 1px solid #82b4ef; }
        QPushButton#changeModel { background: palette(button); border: 1px solid transparent; border-radius: 3px; padding: 3px 8px; }
        QPushButton#changeModel:hover { background: #595959; }
        QPushButton#changeModel:focus { border: 1px solid #82b4ef; }
        QDialogButtonBox#modelPickerActions QPushButton:disabled { background: palette(mid); color: #909090; }
        QFrame#viewportControls { background: palette(base); border-top: 1px solid palette(shadow); }
        QLabel[viewportHint="true"] { color: palette(placeholder-text); font-size: 11px; }
        QPlainTextEdit#editorConsole { background: palette(base); color: palette(placeholder-text); }
        QPushButton#newProject:focus, QPushButton#openProject:focus, QPushButton#browseProjectLocation:focus,
        QDialogButtonBox#projectActions QPushButton:focus, QLineEdit#projectName:focus, QLineEdit#projectLocation:focus,
        QListWidget#recentProjects:focus, QTreeView#sceneEntities:focus, QTreeWidget#sceneComponents:focus,
        QToolButton#addComponent:focus, QPushButton#addEntity:focus, QToolButton#panelMenu:focus,
        QTreeWidget#modelChoices:focus, QDialogButtonBox#modelPickerActions QPushButton:focus,
        QTreeWidget#assetTree:focus, QTreeWidget#sceneTree:focus, QWidget#assetsPanel QPushButton:focus, QWidget#scenesPanel QPushButton:focus,
        QPushButton#resetWorkspace:focus { border: 1px solid #82b4ef; }
        QMenu { background: palette(base); border: 1px solid palette(shadow); padding: 4px; }
        QMenu::item { padding: 4px 18px; border-radius: 3px; }
        QMenu::item:selected { background: palette(highlight); color: palette(highlighted-text); }
        QMenu::item:disabled { color: #909090; }
    )"));
}

}  // namespace sl::editor
