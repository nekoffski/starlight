#include "OutlinerWidget.hh"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QTreeView>
#include <QVBoxLayout>
#include <algorithm>

#include "scene/SceneSession.hh"

namespace sl::editor {
namespace {

enum class EntityIcon { empty, model, light };

QIcon makeEntityIcon(EntityIcon kind) {
    QPixmap glyph(32, 32);
    glyph.setDevicePixelRatio(2.0);
    glyph.fill(Qt::transparent);
    QPainter painter(&glyph);
    painter.setRenderHint(QPainter::Antialiasing);
    switch (kind) {
        case EntityIcon::empty:
            painter.setPen(QPen(QColor{0xc8c8c8}, 1.25));
            painter.drawRoundedRect(QRectF{4, 4, 8, 8}, 1, 1);
            break;
        case EntityIcon::model:
            painter.setPen(QPen(QColor{0xffad55}, 1.15));
            painter.drawPolygon(
                QPolygonF{
                    {8, 2}, {13.5, 5}, {13.5, 11}, {8, 14}, {2.5, 11}, {2.5, 5}
                }
            );
            painter.drawPolyline(QPolygonF{{2.5, 5}, {8, 8}, {13.5, 5}});
            painter.drawLine(QPointF{8, 8}, QPointF{8, 14});
            break;
        case EntityIcon::light:
            painter.setPen(
                QPen(QColor{0xffe58c}, 1.2, Qt::SolidLine, Qt::RoundCap)
            );
            painter.drawEllipse(QRectF{5, 5, 6, 6});
            for (const auto& tip :
                 {QPointF{8, 1}, QPointF{15, 8}, QPointF{8, 15},
                  QPointF{1, 8}}) {
                const QPointF center{8, 8};
                painter.drawLine(tip, center + (tip - center) * 0.74);
            }
            break;
    }
    painter.end();
    return QIcon(glyph);
}

QIcon entityIcon(EntityView entity) {
    if (entity.read<ModelComponent>()) {
        return makeEntityIcon(EntityIcon::model);
    }
    if (entity.read<PointLightComponent>() ||
        entity.read<DirectionalLightComponent>()) {
        return makeEntityIcon(EntityIcon::light);
    }
    return makeEntityIcon(EntityIcon::empty);
}

}  // namespace

OutlinerWidget::OutlinerWidget(SceneSession& session)
    : m_session(session),
      m_view(new QTreeView(this)),
      m_model(new QStandardItemModel(this)),
      m_count(new QLabel(this)),
      m_error(new QLabel(this)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(1);
    auto* add = new QPushButton(QStringLiteral("+ Add Entity"), this);
    add->setObjectName(QStringLiteral("addEntity"));
    auto* actions = new QHBoxLayout;
    actions->setContentsMargins(8, 4, 8, 4);
    m_count->setObjectName(QStringLiteral("entityCount"));
    actions->addWidget(m_count);
    actions->addStretch();
    actions->addWidget(add);
    layout->addLayout(actions);

    m_view->setObjectName(QStringLiteral("sceneEntities"));
    m_view->setModel(m_model);
    m_view->setAlternatingRowColors(true);
    m_view->setHeaderHidden(true);
    m_view->setRootIsDecorated(false);
    m_view->setIconSize(QSize{16, 16});
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(m_view);
    m_error->setProperty("editorError", true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->setWordWrap(true);
    m_error->hide();
    layout->addWidget(m_error);

    connect(add, &QPushButton::clicked, this, [this] {
        const auto result = m_session.addEntity();
        m_error->setVisible(not result);
        if (not result) {
            m_error->setText(QString::fromStdString(result.error().message()));
        }
    });
    connect(
        m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this,
        [this] {
            const auto rows = m_view->selectionModel()->selectedRows();
            const Opt<EntityView> selection =
                rows.isEmpty() ? Opt<EntityView>{}
                               : m_rows.at(rows.first().row());
            const auto result = m_session.selectEntity(selection);
            if (not result) {
                m_error->setText(
                    QString::fromStdString(result.error().message())
                );
                m_error->show();
                showSelection();
            }
        }
    );
    connect(
        &m_session, &SceneSession::entitiesChanged, this,
        &OutlinerWidget::rebuildRows
    );
    connect(
        &m_session, &SceneSession::selectionChanged, this,
        &OutlinerWidget::showSelection
    );
    connect(
        &m_session, &SceneSession::componentsChanged, this,
        &OutlinerWidget::updateSelectedIcon
    );
    rebuildRows();
}

void OutlinerWidget::rebuildRows() {
    const QSignalBlocker block{m_view->selectionModel()};
    const auto rows = m_session.entities();
    if (rows.size() < m_rows.size() ||
        not std::equal(m_rows.begin(), m_rows.end(), rows.begin())) {
        m_model->removeRows(0, m_model->rowCount());
        m_rows.clear();
    }
    const auto previousSize = m_rows.size();
    m_rows = rows;
    m_count->setText(
        m_rows.size() == 1 ? QStringLiteral("1 entity")
                           : QStringLiteral("%1 entities").arg(m_rows.size())
    );
    for (size_t i = previousSize; i < m_rows.size(); ++i) {
        const auto& entity = m_rows[i];
        const auto name = entity.read<Name>();
        m_model->appendRow(new QStandardItem(
            entityIcon(entity), name && not name->get().empty()
                                    ? QString::fromStdString(name->get())
                                    : QStringLiteral("Untitled Entity")
        ));
    }
    showSelection();
}

void OutlinerWidget::updateSelectedIcon() {
    const auto selected = m_view->selectionModel()->selectedRows();
    const auto entity = m_session.selectedEntity();
    if (not selected.empty() && entity) {
        m_model->itemFromIndex(selected.first())->setIcon(entityIcon(*entity));
    }
}

void OutlinerWidget::showSelection() {
    auto* selection = m_view->selectionModel();
    const QSignalBlocker block{selection};
    const auto selected = m_session.selectedEntity();
    const auto row =
        selected ? std::ranges::find(m_rows, *selected) : m_rows.end();
    if (row == m_rows.end()) {
        selection->clear();
        return;
    }
    const auto index =
        m_model->index(static_cast<int>(row - m_rows.begin()), 0);
    selection->setCurrentIndex(
        index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows
    );
}

}  // namespace sl::editor
