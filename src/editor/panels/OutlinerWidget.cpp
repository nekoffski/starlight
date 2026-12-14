#include "OutlinerWidget.hh"

#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QTreeView>
#include <QVBoxLayout>
#include <algorithm>

#include "scene/SceneSession.hh"

namespace sl::editor {

OutlinerWidget::OutlinerWidget(SceneSession& session)
    : m_session(session),
      m_view(new QTreeView(this)),
      m_model(new QStandardItemModel(this)),
      m_error(new QLabel(this)) {
    auto* layout = new QVBoxLayout(this);
    auto* add = new QPushButton(QStringLiteral("Add Entity"), this);
    add->setObjectName(QStringLiteral("addEntity"));
    layout->addWidget(add);
    m_view->setObjectName(QStringLiteral("sceneEntities"));
    m_view->setModel(m_model);
    m_view->setHeaderHidden(true);
    m_view->setRootIsDecorated(false);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(m_view);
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
    rebuildRows();
}

void OutlinerWidget::rebuildRows() {
    const QSignalBlocker block{m_view->selectionModel()};
    m_model->clear();
    m_rows = m_session.entities();
    for (const auto& entity : m_rows) {
        const auto name = entity.read<Name>();
        m_model->appendRow(new QStandardItem(
            name && not name->get().empty()
                ? QString::fromStdString(name->get())
                : QStringLiteral("Untitled Entity")
        ));
    }
    showSelection();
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
