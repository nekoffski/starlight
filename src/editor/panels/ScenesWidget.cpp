#include "ScenesWidget.hh"

#include <QAction>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QMap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSet>
#include <QSizePolicy>
#include <QStringList>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <QVariant>
#include <kcore/io/FileSystem.hh>
#include <utility>

#include "project/ProjectScenes.hh"
#include "scene/SceneDocument.hh"
#include "scene/SceneFileActions.hh"

namespace sl::editor {
namespace {

constexpr int pathRole = Qt::UserRole;
constexpr int folderRole = Qt::UserRole + 1;
constexpr int folderIndent = 16;
constexpr int errorLines = 3;
constexpr int rowHeight = 22;

}  // namespace

ScenesWidget::ScenesWidget(
    const ProjectScenes& scenes, const SceneDocument& document,
    SceneFileActions& actions, QIcon folderIcon, QIcon sceneIcon,
    QWidget* parent
)
    : QWidget(parent),
      m_scenes(scenes),
      m_document(document),
      m_actions(actions),
      m_folderIcon(std::move(folderIcon)),
      m_sceneIcon(std::move(sceneIcon)),
      m_tree(new QTreeWidget(this)),
      m_errors(new QPlainTextEdit(this)),
      m_createFolder(new QPushButton(tr("New Folder…"), this)),
      m_open(new QAction(tr("Open"), this)),
      m_rename(new QAction(tr("Rename…"), this)),
      m_move(new QAction(tr("Move…"), this)),
      m_delete(new QAction(tr("Delete…"), this)) {
    setObjectName(QStringLiteral("scenesPanel"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    auto* commands = new QHBoxLayout;
    commands->setContentsMargins(8, 4, 8, 0);
    commands->setSpacing(4);
    m_createFolder->setObjectName(QStringLiteral("createSceneFolder"));
    auto* refresh = new QPushButton(tr("Refresh"), this);
    refresh->setObjectName(QStringLiteral("refreshScenes"));
    commands->addWidget(m_createFolder);
    commands->addWidget(refresh);
    commands->addStretch();
    layout->addLayout(commands);

    m_tree->setObjectName(QStringLiteral("sceneTree"));
    m_tree->setAccessibleName(tr("Project scenes"));
    m_tree->setColumnCount(2);
    m_tree->setHeaderHidden(true);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tree->setAlternatingRowColors(true);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setTextElideMode(Qt::ElideMiddle);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tree->setIndentation(folderIndent);
    m_tree->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    m_tree->setMinimumHeight(2 * rowHeight + 2);
    m_tree->setContextMenuPolicy(Qt::ActionsContextMenu);
    layout->addWidget(m_tree, 1);

    m_errors->setObjectName(QStringLiteral("sceneErrors"));
    m_errors->setAccessibleName(tr("Scene catalog issues"));
    m_errors->setReadOnly(true);
    m_errors->setFrameShape(QFrame::NoFrame);
    m_errors->setMinimumHeight(fontMetrics().height() + 4);
    m_errors->setMaximumHeight(fontMetrics().height() * errorLines + 8);
    m_errors->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    layout->addWidget(m_errors, 1);

    m_open->setObjectName(QStringLiteral("openSelectedScene"));
    m_rename->setObjectName(QStringLiteral("renameSceneEntry"));
    m_move->setObjectName(QStringLiteral("moveSceneEntry"));
    m_delete->setObjectName(QStringLiteral("deleteSceneEntry"));
    m_open->setShortcuts(
        {QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)}
    );
    m_rename->setShortcut(QKeySequence(Qt::Key_F2));
    m_delete->setShortcuts(QKeySequence::Delete);
    for (auto* action : {m_open, m_rename, m_move, m_delete}) {
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        m_tree->addAction(action);
    }

    connect(m_createFolder, &QPushButton::clicked, this, [this] {
        const auto selected = selectedPath();
        m_actions.createFolder(
            selectedFolder() ? selected : kc::Path{selected}.parent().str()
        );
    });
    connect(
        refresh, &QPushButton::clicked, &m_actions,
        &SceneFileActions::refreshScenes
    );
    connect(m_open, &QAction::triggered, this, [this] {
        m_actions.openScene(selectedPath());
    });
    connect(m_rename, &QAction::triggered, this, [this] {
        m_actions.renameEntry(selectedPath());
    });
    connect(m_move, &QAction::triggered, this, [this] {
        m_actions.moveEntry(selectedPath());
    });
    connect(m_delete, &QAction::triggered, this, [this] {
        m_actions.deleteEntry(selectedPath());
    });
    connect(
        m_tree, &QTreeWidget::itemDoubleClicked, this,
        [this](QTreeWidgetItem* item, int) {
            if (not item->data(0, folderRole).toBool()) {
                m_actions.openScene(
                    item->data(0, pathRole).toString().toStdString()
                );
            }
        }
    );
    connect(
        m_tree, &QTreeWidget::currentItemChanged, this,
        &ScenesWidget::updateActions
    );
    connect(
        &m_scenes, &ProjectScenes::catalogChanged, this,
        &ScenesWidget::rebuildTree
    );
    connect(&m_document, &SceneDocument::stateChanged, this, [this] {
        refreshActiveScene(true);
    });

    rebuildTree();
}

Str ScenesWidget::selectedPath() const {
    const auto* row = m_tree->currentItem();
    return row ? row->data(0, pathRole).toString().toStdString()
               : Str{"scenes"};
}

bool ScenesWidget::selectedFolder() const {
    const auto* row = m_tree->currentItem();
    return not row || row->data(0, folderRole).toBool();
}

void ScenesWidget::rebuildTree() {
    const auto selected = selectedPath();
    QSet<QString> expanded;
    for (QTreeWidgetItemIterator row(m_tree); *row; ++row) {
        if ((*row)->isExpanded()) {
            expanded.insert((*row)->data(0, pathRole).toString());
        }
    }

    m_tree->clear();

    const auto rootPath =
        m_scenes.folders().empty() ? Str{"scenes"} : m_scenes.folders().front();
    auto* root = new QTreeWidgetItem(m_tree, {tr("scenes")});
    root->setData(0, pathRole, QString::fromStdString(rootPath));
    root->setData(0, folderRole, true);
    root->setIcon(0, m_folderIcon);
    root->setToolTip(0, QString::fromStdString(rootPath));
    QMap<Str, QTreeWidgetItem*> folders{{rootPath, root}};
    auto* current = root;

    const auto add = [&](const Str& path, bool folder) {
        const kc::Path relative{path};
        auto* parent = folders.value(relative.parent().str(), nullptr);
        if (not parent) {
            return;
        }
        auto* item = new QTreeWidgetItem(
            parent, {QString::fromStdString(relative.filenameWithExtension())}
        );
        item->setData(0, pathRole, QString::fromStdString(path));
        item->setData(0, folderRole, folder);
        item->setIcon(0, folder ? m_folderIcon : m_sceneIcon);
        item->setToolTip(0, QString::fromStdString(path));
        item->setExpanded(expanded.contains(QString::fromStdString(path)));
        if (folder) {
            folders.insert(path, item);
        }
        if (path == selected) {
            current = item;
        }
    };

    for (const auto& folder : m_scenes.folders()) {
        if (folder != rootPath) {
            add(folder, true);
        }
    }
    for (const auto& entry : m_scenes.entries()) {
        add(entry, false);
    }

    root->setExpanded(true);
    m_tree->setCurrentItem(current);

    QStringList errors;
    for (const auto& issue : m_scenes.issues()) {
        errors.push_back(QString::fromStdString(issue));
    }
    const auto diagnostic = errors.join(u'\n');
    m_errors->setPlainText(diagnostic);
    m_errors->setToolTip(diagnostic);
    m_errors->setVisible(not errors.empty());

    const bool activeChanged = m_displayedActive != m_document.activeScene();
    m_displayedActive.reset();
    refreshActiveScene(activeChanged);
    updateActions();
}

void ScenesWidget::refreshActiveScene(bool scroll) {
    if (m_displayedActive == m_document.activeScene()) {
        return;
    }
    m_displayedActive = m_document.activeScene();
    for (QTreeWidgetItemIterator row(m_tree); *row; ++row) {
        auto* item = *row;
        const auto path = item->data(0, pathRole).toString().toStdString();
        const bool active =
            m_displayedActive == path && not item->data(0, folderRole).toBool();
        item->setText(1, active ? tr("Active") : QString{});
        auto font = item->font(0);
        font.setBold(active);
        item->setFont(0, font);

        if (active) {
            for (auto* parent = item->parent(); parent;
                 parent = parent->parent()) {
                parent->setExpanded(true);
            }
            if (scroll) {
                m_tree->scrollToItem(item);
            }
        }
    }
}

void ScenesWidget::updateActions() {
    const auto* row = m_tree->currentItem();
    const bool manageable = row && row->parent();

    m_open->setEnabled(manageable && not selectedFolder());
    m_rename->setEnabled(manageable);
    m_move->setEnabled(manageable);
    m_delete->setEnabled(manageable);
    m_createFolder->setEnabled(not m_scenes.folders().empty());
}

}  // namespace sl::editor
