#include "PanoramaPickerDialog.hh"

#include <QDialogButtonBox>
#include <QLabel>
#include <QPalette>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QVariant>

#include "WorkspaceIcon.hh"
#include "project/ProjectAssets.hh"

namespace sl::editor {

PanoramaPickerDialog::PanoramaPickerDialog(
    const ProjectAssets& assets, Opt<AssetGuid> selected, QWidget* parent
)
    : QDialog(parent),
      m_assets(assets),
      m_panoramas(new QTreeWidget(this)),
      m_empty(
          new QLabel(QStringLiteral("Import an HDR panorama in Assets."), this)
      ) {
    setWindowTitle(QStringLiteral("Choose Skybox"));
    resize(420, 360);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    m_panoramas->setObjectName(QStringLiteral("panoramaChoices"));
    m_panoramas->setAccessibleName(QStringLiteral("Project panoramas"));
    m_panoramas->setHeaderHidden(true);
    m_panoramas->setAlternatingRowColors(true);
    m_panoramas->setRootIsDecorated(false);
    m_panoramas->setTextElideMode(Qt::ElideMiddle);
    m_panoramas->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(m_panoramas, 1);

    m_empty->setWordWrap(true);
    layout->addWidget(m_empty);

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this
    );
    buttons->setObjectName(QStringLiteral("panoramaPickerActions"));
    m_choose = buttons->button(QDialogButtonBox::Ok);
    m_choose->setText(QStringLiteral("Choose"));
    m_choose->setDefault(true);
    layout->addWidget(buttons);

    connect(m_panoramas, &QTreeWidget::currentItemChanged, this, [this] {
        updateActions();
    });
    const auto acceptSelection = [this] {
        if (selectedSource()) {
            accept();
        }
    };
    connect(m_panoramas, &QTreeWidget::itemActivated, this, acceptSelection);
    connect(buttons, &QDialogButtonBox::accepted, this, acceptSelection);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(&m_assets, &ProjectAssets::catalogChanged, this, [this] {
        rebuild(selectedSource());
    });

    rebuild(selected);
    m_panoramas->setFocus();
}

void PanoramaPickerDialog::rebuild(Opt<AssetGuid> selected) {
    m_panoramas->clear();
    const auto icon = WorkspaceIcon::panorama(palette().color(QPalette::Text));
    QTreeWidgetItem* current = nullptr;
    for (const auto& entry : m_assets.entries()) {
        if (entry.kind != AssetKind::panorama) {
            continue;
        }
        const auto text = QString::fromStdString(entry.path);
        auto* row = new QTreeWidgetItem(m_panoramas, {text});
        row->setData(
            0, Qt::UserRole, QString::fromStdString(entry.guid.text())
        );
        row->setToolTip(0, text);
        row->setIcon(0, icon);
        if (selected == entry.guid) {
            current = row;
        }
    }

    if (not selected && m_panoramas->topLevelItemCount() > 0) {
        current = m_panoramas->topLevelItem(0);
    }
    m_panoramas->setCurrentItem(current);
    if (current) {
        m_panoramas->scrollToItem(current);
    }

    m_empty->setVisible(m_panoramas->topLevelItemCount() == 0);
    updateActions();
}

void PanoramaPickerDialog::updateActions() {
    m_choose->setEnabled(selectedSource().has_value());
}

Opt<AssetGuid> PanoramaPickerDialog::selectedSource() const {
    const auto* row = m_panoramas->currentItem();
    if (row) {
        const auto guid = AssetGuid::parse(
            row->data(0, Qt::UserRole).toString().toStdString()
        );
        if (guid) {
            return *guid;
        }
    }
    return {};
}

}  // namespace sl::editor
