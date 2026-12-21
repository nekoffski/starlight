#include "AssetsWidget.hh"

#include <QFileDialog>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QMap>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSizePolicy>
#include <QStringList>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <QVariant>
#include <kcore/io/FileSystem.hh>

#include "WorkspaceIcon.hh"
#include "models/ModelSource.hh"
#include "project/ProjectAssets.hh"

namespace sl::editor {
namespace {
constexpr int errorLines = 3;
constexpr int errorVerticalPadding = 8;
constexpr int folderIndent = 16;
}  // namespace

struct AssetsWidget::Selection {
    Str folder;
    Opt<AssetGuid> asset;
    Opt<PrimitiveShape> primitive;
};

AssetsWidget::AssetsWidget(ProjectAssets& assets, QWidget* parent)
    : QWidget(parent),
      m_assets(assets),
      m_tree(new QTreeWidget(this)),
      m_errors(new QPlainTextEdit(this)) {
    setObjectName(QStringLiteral("assetsPanel"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    auto* commands = new QHBoxLayout;
    commands->setContentsMargins(8, 4, 8, 0);
    commands->setSpacing(4);
    auto* add = new QPushButton(QStringLiteral("Import…"), this);
    add->setObjectName(QStringLiteral("importAsset"));
    auto* refresh = new QPushButton(QStringLiteral("Refresh"), this);
    refresh->setObjectName(QStringLiteral("refreshAssets"));
    commands->addWidget(add);
    commands->addWidget(refresh);
    commands->addStretch();
    layout->addLayout(commands);

    m_tree->setObjectName(QStringLiteral("assetTree"));
    m_tree->setAccessibleName(QStringLiteral("Project assets"));
    m_tree->setHeaderHidden(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setTextElideMode(Qt::ElideMiddle);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tree->setIndentation(folderIndent);
    m_tree->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    layout->addWidget(m_tree, 1);

    m_errors->setObjectName(QStringLiteral("assetErrors"));
    m_errors->setReadOnly(true);
    m_errors->setFrameShape(QFrame::NoFrame);
    m_errors->setMaximumHeight(
        fontMetrics().height() * errorLines + errorVerticalPadding
    );
    m_errors->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    layout->addWidget(m_errors, 1);

    connect(add, &QPushButton::clicked, this, &AssetsWidget::importAsset);
    connect(refresh, &QPushButton::clicked, &m_assets, &ProjectAssets::refresh);
    connect(&m_assets, &ProjectAssets::catalogChanged, this, [this] {
        rebuildTree(selection());
        showErrors();
    });

    rebuildTree({});
    showErrors();
}

AssetsWidget::Selection AssetsWidget::selection() const {
    const auto* row = m_tree->currentItem();
    return row ? row->data(0, Qt::UserRole).value<Selection>() : Selection{};
}

void AssetsWidget::rebuildTree(const Selection& selected) {
    const auto folderIcon =
        WorkspaceIcon::folder(palette().color(QPalette::Text));
    const auto modelIcon = WorkspaceIcon::model();
    const auto panoramaIcon =
        WorkspaceIcon::panorama(palette().color(QPalette::Text));

    m_tree->clear();
    auto* root = new QTreeWidgetItem(m_tree, {QStringLiteral("assets")});
    root->setIcon(0, folderIcon);
    auto* current = root;
    QMap<Str, QTreeWidgetItem*> folders{{Str{}, root}};

    const auto addRow = [&](const kc::Path& path, const QIcon& icon,
                            const Selection& value) {
        auto* row = new QTreeWidgetItem(
            folders.value(path.parent().str()),
            {QString::fromStdString(path.filenameWithExtension())}
        );
        row->setData(0, Qt::UserRole, QVariant::fromValue(value));
        row->setIcon(0, icon);
        row->setToolTip(
            0, QStringLiteral("assets/") + QString::fromStdString(path.str())
        );
        return row;
    };

    for (const auto& folder : m_assets.folders()) {
        auto* row = addRow(folder, folderIcon, {.folder = folder});
        folders.insert(folder, row);
        if (not selected.asset && not selected.primitive &&
            folder == selected.folder) {
            current = row;
        }
    }

    for (const auto& entry : m_assets.entries()) {
        const kc::Path path{entry.path};
        auto* row = addRow(
            path, entry.kind == AssetKind::model ? modelIcon : panoramaIcon,
            {.folder = path.parent().str(), .asset = entry.guid}
        );
        if (selected.asset == entry.guid) {
            current = row;
        }
    }

    auto* builtins = new QTreeWidgetItem(m_tree, {QStringLiteral("Built-in")});
    builtins->setIcon(0, folderIcon);
    for (const auto& builtin : builtinModels) {
        const auto source = builtin.shape;
        auto* row = new QTreeWidgetItem(
            builtins, {QString::fromStdString(Str{builtin.label})}
        );
        row->setData(
            0, Qt::UserRole, QVariant::fromValue(Selection{.primitive = source})
        );
        row->setIcon(0, modelIcon);
        row->setToolTip(0, QStringLiteral("Built-in / ") + row->text(0));
        if (selected.primitive == source) {
            current = row;
        }
    }

    builtins->setExpanded(true);
    root->setExpanded(true);
    m_tree->setCurrentItem(current);
    m_tree->scrollToItem(current);
}

void AssetsWidget::showErrors(const QString& error) {
    QStringList messages;
    if (not error.isEmpty()) {
        messages << error;
    }
    for (const auto& issue : m_assets.issues()) {
        messages << QString::fromStdString(issue);
    }
    m_errors->setPlainText(messages.join('\n'));
    m_errors->setVisible(not messages.isEmpty());
}

void AssetsWidget::importAsset() {
    const auto selected = selection();
    const auto source = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Import into assets/%1")
            .arg(QString::fromStdString(selected.folder)),
        {}, QString::fromStdString(ProjectAssets::importFilter())
    );
    if (source.isEmpty()) {
        return;
    }

    const kc::Path path{source.toStdString()};
    const auto imported = m_assets.importAsset(path, selected.folder);
    if (not imported) {
        showErrors(QString::fromStdString(imported.error().message()));
        return;
    }

    for (QTreeWidgetItemIterator row(m_tree); *row; ++row) {
        const auto value = (*row)->data(0, Qt::UserRole).value<Selection>();
        if (value.asset == *imported) {
            m_tree->setCurrentItem(*row);
            m_tree->scrollToItem(*row);
            break;
        }
    }
    showErrors();
    m_tree->setFocus();
}
}  // namespace sl::editor
