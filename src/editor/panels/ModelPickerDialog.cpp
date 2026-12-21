#include "ModelPickerDialog.hh"

#include <QDialogButtonBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QVariant>

#include "WorkspaceIcon.hh"
#include "project/ProjectAssets.hh"

namespace sl::editor {

ModelPickerDialog::ModelPickerDialog(
    const ProjectAssets& assets, Opt<ModelSource> selected, QWidget* parent
)
    : QDialog(parent), m_models(new QTreeWidget(this)) {
    setWindowTitle(QStringLiteral("Choose Model"));
    resize(420, 360);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(8);

    m_models->setObjectName(QStringLiteral("modelChoices"));
    m_models->setAccessibleName(QStringLiteral("Available models"));
    m_models->setHeaderHidden(true);
    m_models->setAlternatingRowColors(true);
    m_models->setIndentation(16);
    m_models->setTextElideMode(Qt::ElideMiddle);
    m_models->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(m_models, 1);

    auto* builtins =
        new QTreeWidgetItem(m_models, {QStringLiteral("Built-in")});
    auto* project = new QTreeWidgetItem(m_models, {QStringLiteral("Project")});
    for (auto* group : {builtins, project}) {
        group->setFlags(group->flags() & ~Qt::ItemIsSelectable);
        group->setExpanded(true);
    }

    const auto modelIcon = WorkspaceIcon::model();
    QTreeWidgetItem* current = nullptr;
    const auto add = [&](QTreeWidgetItem* group, const ModelSource& source,
                         const QString& label) {
        auto* row = new QTreeWidgetItem(group, {label});
        row->setData(0, Qt::UserRole, QVariant::fromValue(source));
        row->setToolTip(0, label);
        row->setIcon(0, modelIcon);
        if (not current || selected == source) {
            current = row;
        }
    };

    for (const auto& builtin : builtinModels) {
        add(builtins, builtin.shape,
            QString::fromStdString(Str{builtin.label}));
    }
    for (const auto& entry : assets.entries()) {
        if (entry.kind == AssetKind::model) {
            add(project, entry.guid, QString::fromStdString(entry.path));
        }
    }

    m_models->setCurrentItem(current);
    m_models->scrollToItem(current);

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this
    );
    buttons->setObjectName(QStringLiteral("modelPickerActions"));
    auto* choose = buttons->button(QDialogButtonBox::Ok);
    choose->setText(QStringLiteral("Choose"));
    choose->setDefault(true);
    choose->setEnabled(selectedSource().has_value());
    layout->addWidget(buttons);

    connect(m_models, &QTreeWidget::currentItemChanged, this, [this, choose] {
        choose->setEnabled(selectedSource().has_value());
    });
    const auto acceptSelection = [this] {
        if (selectedSource()) {
            accept();
        }
    };
    connect(m_models, &QTreeWidget::itemActivated, this, acceptSelection);
    connect(buttons, &QDialogButtonBox::accepted, this, acceptSelection);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    m_models->setFocus();
}

Opt<ModelSource> ModelPickerDialog::selectedSource() const {
    const auto* row = m_models->currentItem();
    if (row && row->data(0, Qt::UserRole).isValid()) {
        return row->data(0, Qt::UserRole).value<ModelSource>();
    }
    return {};
}

}  // namespace sl::editor
