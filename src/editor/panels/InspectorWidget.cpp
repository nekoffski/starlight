#include "InspectorWidget.hh"

#include <QBrush>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPalette>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <array>

#include "scene/SceneSession.hh"

namespace sl::editor {
namespace {

struct ComponentAction {
    ComponentKind kind;
    QString label;
};

const std::array componentActions{
    ComponentAction{ComponentKind::transform, QStringLiteral("Transform")},
    ComponentAction{ComponentKind::model, QStringLiteral("Model")},
    ComponentAction{ComponentKind::pointLight, QStringLiteral("Point Light")},
    ComponentAction{
        ComponentKind::directionalLight, QStringLiteral("Directional Light")
    },
};

QString number(f32 value) { return QString::number(value, 'g', 4); }

QString vectorText(Vec3f value) {
    return QStringLiteral("%1, %2, %3")
        .arg(number(value.x), number(value.y), number(value.z));
}

void addProperty(
    QTreeWidgetItem& section, const QString& label, const QString& value
) {
    auto* property = new QTreeWidgetItem(&section, {label, value});
    property->setForeground(
        0, section.treeWidget()->palette().brush(QPalette::PlaceholderText)
    );
    property->setTextAlignment(0, Qt::AlignRight | Qt::AlignVCenter);
    property->setBackground(
        1, section.treeWidget()->palette().brush(QPalette::AlternateBase)
    );
    property->setToolTip(0, label);
    property->setToolTip(1, value);
}

QTreeWidgetItem* addSection(QTreeWidget& tree, const QString& label) {
    auto* section = new QTreeWidgetItem(&tree, {label});
    section->setFirstColumnSpanned(true);
    section->setBackground(0, tree.palette().brush(QPalette::Mid));

    auto type = tree.font();
    type.setWeight(QFont::DemiBold);
    section->setFont(0, type);
    return section;
}

}  // namespace

InspectorWidget::InspectorWidget(SceneSession& session)
    : m_session(session),
      m_heading(new QLabel(this)),
      m_add(new QToolButton(this)),
      m_components(new QTreeWidget(this)),
      m_error(new QLabel(this)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->setSpacing(4);

    m_heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_heading->setTextFormat(Qt::PlainText);
    m_heading->setObjectName(QStringLiteral("selectedEntityName"));
    layout->addWidget(m_heading);

    m_components->setObjectName(QStringLiteral("sceneComponents"));
    m_components->setHeaderHidden(true);
    m_components->setColumnCount(2);
    m_components->setSelectionMode(QAbstractItemView::NoSelection);
    m_components->setIndentation(14);
    // Reserve room for the longest label regardless of the current selection.
    m_components->header()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_components->header()->setStretchLastSection(false);
    m_components->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    constexpr int labelPadding = 20;
    m_components->setColumnWidth(
        0, m_components->fontMetrics().horizontalAdvance(
               QStringLiteral("Casts Shadows")
           ) + 2 * m_components->indentation() +
               labelPadding
    );

    m_add->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_add->setObjectName(QStringLiteral("addComponent"));
    m_add->setText(QStringLiteral("Add Component"));
    m_add->setPopupMode(QToolButton::InstantPopup);

    auto* menu = new QMenu(m_add);
    m_add->setMenu(menu);
    m_actions.reserve(componentActions.size());
    for (const auto& item : componentActions) {
        auto* action = menu->addAction(item.label);
        m_actions.push_back(action);
        connect(action, &QAction::triggered, this, [this, kind = item.kind] {
            const auto result = m_session.addComponent(kind);
            m_error->setVisible(not result);
            if (not result) {
                m_error->setText(
                    QString::fromStdString(result.error().message())
                );
            }
        });
    }

    layout->addWidget(m_add);
    layout->addWidget(m_components, 1);

    m_error->setProperty("editorError", true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->setWordWrap(true);
    m_error->hide();
    layout->addWidget(m_error);

    connect(&m_session, &SceneSession::selectionChanged, this, [this] {
        m_error->hide();
        refresh();
    });
    connect(
        &m_session, &SceneSession::componentsChanged, this,
        &InspectorWidget::refresh
    );
    connect(
        &m_session, &SceneSession::entitiesChanged, this,
        &InspectorWidget::refresh
    );

    refresh();
}

void InspectorWidget::refresh() {
    const auto entity = m_session.selectedEntity();
    m_components->clear();
    m_add->setEnabled(entity.has_value());

    if (not entity) {
        m_heading->setText(QStringLiteral("No entity selected"));
        m_heading->setToolTip({});
        return;
    }

    const auto name = entity->read<Name>();
    m_heading->setText(
        name && not name->get().empty() ? QString::fromStdString(name->get())
                                        : QStringLiteral("Untitled Entity")
    );

    m_heading->setToolTip(m_heading->text());
    for (size_t i = 0; i < componentActions.size(); ++i) {
        const auto& item = componentActions[i];
        const auto allowed = m_session.canAddComponent(item.kind);
        m_actions[i]->setEnabled(allowed.has_value());
        m_actions[i]->setText(
            allowed ? item.label
                    : QStringLiteral("%1 (%2)").arg(
                          item.label,
                          QString::fromStdString(allowed.error().message())
                      )
        );
    }

    if (const auto transform = entity->read<Transform>()) {
        auto* section = addSection(*m_components, QStringLiteral("Transform"));
        const auto& matrix = transform->entityToWorld;
        addProperty(
            *section, QStringLiteral("Location X"), number(matrix[3].x)
        );
        addProperty(*section, QStringLiteral("Y"), number(matrix[3].y));
        addProperty(*section, QStringLiteral("Z"), number(matrix[3].z));

        auto* matrixGroup =
            new QTreeWidgetItem(section, {QStringLiteral("World Matrix")});
        matrixGroup->setFirstColumnSpanned(true);
        for (int row = 0; row < 4; ++row) {
            addProperty(
                *matrixGroup, QStringLiteral("Row %1").arg(row + 1),
                QStringLiteral("%1, %2, %3, %4")
                    .arg(
                        number(matrix[0][row]), number(matrix[1][row]),
                        number(matrix[2][row]), number(matrix[3][row])
                    )
            );
        }
    }

    if (const auto model = entity->read<ModelComponent>()) {
        auto* section = addSection(*m_components, QStringLiteral("Model"));
        const auto& name = model->model->nodes().front().name;
        addProperty(
            *section, QStringLiteral("Asset"), QString::fromStdString(name)
        );
    }

    if (const auto point = entity->read<PointLightComponent>()) {
        auto* section =
            addSection(*m_components, QStringLiteral("Point Light"));
        addProperty(
            *section, QStringLiteral("Color"), vectorText(point->color)
        );
        addProperty(
            *section, QStringLiteral("Intensity"), number(point->intensity)
        );
        addProperty(*section, QStringLiteral("Range"), number(point->range));
        addProperty(
            *section, QStringLiteral("Casts Shadows"),
            point->castsShadows ? QStringLiteral("Yes") : QStringLiteral("No")
        );
    }

    if (const auto directional = entity->read<DirectionalLightComponent>()) {
        auto* section =
            addSection(*m_components, QStringLiteral("Directional Light"));
        const auto light = directional->light();
        addProperty(
            *section, QStringLiteral("Direction"),
            vectorText(light->directionTo)
        );
        addProperty(
            *section, QStringLiteral("Intensity"), number(light->intensity)
        );
    }

    for (int i = 0; i < m_components->topLevelItemCount(); ++i) {
        m_components->topLevelItem(i)->setExpanded(true);
    }
}

}  // namespace sl::editor
