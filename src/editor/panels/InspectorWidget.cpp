#include "InspectorWidget.hh"

#include <QAction>
#include <QBrush>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPalette>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <variant>

#include "ModelPickerDialog.hh"
#include "project/ProjectAssets.hh"
#include "scene/SceneSession.hh"

namespace sl::editor {
namespace {

struct ComponentAction {
    ComponentKind kind;
    QString label;
};

const std::array componentActions{
    ComponentAction{ComponentKind::transform, QStringLiteral("Transform")},
    ComponentAction{ComponentKind::pointLight, QStringLiteral("Point Light")},
    ComponentAction{
        ComponentKind::directionalLight, QStringLiteral("Directional Light")
    },
};

struct TransformProperty {
    const char* name;
    const char* label;
    const char* unit;
    Vec3f TransformValues::* value;
};

constexpr std::array transformProperties{
    TransformProperty{"position", "Position", "", &TransformValues::position},
    TransformProperty{
        "rotation", "Rotation", "°", &TransformValues::rotationDegrees
    },
    TransformProperty{"scale", "Scale", "", &TransformValues::scale},
};

QString transformNumber(f32 value) {
    return QString::number(value, 'g', std::numeric_limits<f32>::max_digits10);
}

QString number(f32 value) { return QString::number(value, 'g', 4); }

QString vectorText(Vec3f value) {
    return QStringLiteral("%1, %2, %3")
        .arg(number(value.x), number(value.y), number(value.z));
}

QTreeWidgetItem* addProperty(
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
    return property;
}

void setPropertyControl(QTreeWidgetItem& row, QWidget& control) {
    // The tree style applies padding around each item widget.
    constexpr int itemVerticalPadding = 4;
    control.ensurePolished();
    row.setSizeHint(
        1, QSize{0, control.sizeHint().height() + 2 * itemVerticalPadding}
    );
    row.treeWidget()->setItemWidget(&row, 1, &control);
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

InspectorWidget::InspectorWidget(SceneSession& session, ProjectAssets& assets)
    : m_session(session),
      m_assets(assets),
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
    m_components->setTextElideMode(Qt::ElideMiddle);
    m_components->setColumnCount(2);
    m_components->setSelectionMode(QAbstractItemView::NoSelection);
    m_components->setIndentation(14);
    // Reserve room for the longest label regardless of the current selection.
    m_components->header()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_components->header()->setStretchLastSection(false);
    m_components->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    constexpr int labelPadding = 16;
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
    m_addModel = new QAction(QStringLiteral("Model…"), menu);
    m_actions.reserve(componentActions.size());
    for (const auto& item : componentActions) {
        if (item.kind == ComponentKind::pointLight) {
            menu->addAction(m_addModel);
        }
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

    connect(m_addModel, &QAction::triggered, this, [this] {
        chooseModel(ModelEdit::add);
    });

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
    connect(
        &m_assets, &ProjectAssets::catalogChanged, this,
        &InspectorWidget::refreshModelSource
    );
    connect(
        &m_session, &SceneSession::transformChanged, this,
        &InspectorWidget::refreshTransform
    );

    refresh();
}

void InspectorWidget::refresh() {
    const QScopedValueRollback refreshing{m_refreshing, true};
    const auto entity = m_session.selectedEntity();
    m_transformFields.clear();
    m_modelAsset = nullptr;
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

    const auto allowedModel = m_session.canAddModel();
    m_addModel->setEnabled(allowedModel.has_value());
    m_addModel->setText(
        allowedModel
            ? QStringLiteral("Model…")
            : QStringLiteral("Model (%1)")
                  .arg(QString::fromStdString(allowedModel.error().message()))
    );

    if (const auto values = m_session.transformValues(*entity)) {
        auto* section = addSection(*m_components, QStringLiteral("Transform"));
        constexpr std::array axes{"X", "Y", "Z"};
        for (const auto& property : transformProperties) {
            for (int axis = 0; axis < std::ssize(axes); ++axis) {
                const auto label = QStringLiteral("%1 %2%3").arg(
                    QString::fromUtf8(property.label),
                    QString::fromLatin1(axes[axis]),
                    QString::fromUtf8(property.unit)
                );

                auto* row = addProperty(*section, label, {});
                auto* input = new QLineEdit(m_components);
                input->setObjectName(
                    QString::fromLatin1(property.name) +
                    QString::fromLatin1(axes[axis])
                );
                input->setAccessibleName(label);
                input->setProperty("transformField", true);
                const auto initial =
                    transformNumber(((*values).*property.value)[axis]);
                input->setText(initial);
                input->setToolTip(initial);
                input->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                setPropertyControl(*row, *input);

                if (not m_transformFields.empty()) {
                    QWidget::setTabOrder(m_transformFields.back().input, input);
                }
                const TransformField field{input, property.value, axis};
                m_transformFields.push_back(field);

                connect(
                    input, &QLineEdit::editingFinished, this,
                    [this, target = *entity, field] {
                        if (m_refreshing ||
                            m_session.selectedEntity() != target) {
                            return;
                        }
                        auto authored = m_session.transformValues(target);
                        if (not authored) {
                            return;
                        }

                        bool parsed = false;
                        const auto value = field.input->text().toFloat(&parsed);
                        if (not parsed || not std::isfinite(value)) {
                            m_error->setText(
                                QStringLiteral("Enter a finite number")
                            );
                            m_error->show();
                            refreshTransform();
                            return;
                        }

                        auto& coordinate =
                            ((*authored).*field.property)[field.axis];
                        if (coordinate == value) {
                            const auto text = transformNumber(coordinate);
                            field.input->setText(text);
                            field.input->setToolTip(text);
                            field.input->setCursorPosition(0);
                            m_error->hide();
                            return;
                        }

                        coordinate = value;
                        const auto result =
                            m_session.setTransform(target, *authored);
                        if (not result) {
                            m_error->setText(
                                QString::fromStdString(result.error().message())
                            );
                            refreshTransform();
                        }
                        m_error->setVisible(not result);
                    }
                );
            }
        }
    }

    if (entity->read<ModelComponent>()) {
        auto* section = addSection(*m_components, QStringLiteral("Model"));
        m_modelAsset = addProperty(*section, QStringLiteral("Asset"), {});
        refreshModelSource();

        auto* actionRow = new QTreeWidgetItem(section);
        auto* change = new QPushButton(QStringLiteral("Change…"), m_components);
        change->setObjectName(QStringLiteral("changeModel"));
        setPropertyControl(*actionRow, *change);
        connect(change, &QPushButton::clicked, this, [this] {
            chooseModel(ModelEdit::replace);
        });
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

void InspectorWidget::refreshTransform() {
    const auto entity = m_session.selectedEntity();
    const auto values =
        entity ? m_session.transformValues(*entity) : Opt<TransformValues>{};
    if (not values) {
        return;
    }
    for (const auto& field : m_transformFields) {
        const QSignalBlocker block(field.input);
        const auto text =
            transformNumber(((*values).*field.property)[field.axis]);
        field.input->setText(text);
        field.input->setToolTip(text);
        field.input->setCursorPosition(0);
    }
}

void InspectorWidget::refreshModelSource() {
    if (not m_modelAsset) {
        return;
    }
    const auto entity = m_session.selectedEntity();
    const auto source =
        entity ? m_session.modelSource(*entity) : Opt<ModelSource>{};
    QString label = QStringLiteral("Unknown model");
    if (source) {
        if (const auto* shape = std::get_if<PrimitiveShape>(&*source)) {
            const auto builtin =
                std::ranges::find(builtinModels, *shape, &BuiltinModel::shape);
            if (builtin != builtinModels.end()) {
                label = QStringLiteral("Built-in / %1")
                            .arg(QString::fromStdString(Str{builtin->label}));
            }
        } else {
            const auto& guid = std::get<AssetGuid>(*source);
            const auto asset = m_assets.findByGuid(guid);
            label = asset ? QString::fromStdString(asset->path)
                          : QStringLiteral("Missing model (%1)")
                                .arg(QString::fromStdString(guid.text()));
        }
    }
    m_modelAsset->setText(1, label);
    m_modelAsset->setToolTip(1, label);
}

void InspectorWidget::chooseModel(ModelEdit edit) {
    const auto target = m_session.selectedEntity();
    if (not target) {
        return;
    }
    const bool replacing = edit == ModelEdit::replace;
    ModelPickerDialog picker(
        m_assets,
        replacing ? m_session.modelSource(*target) : Opt<ModelSource>{}, this
    );
    if (picker.exec() != QDialog::Accepted) {
        return;
    }
    const auto source = picker.selectedSource();
    if (not source) {
        return;
    }

    const auto result = replacing ? m_session.setModel(*target, *source)
                                  : m_session.addModel(*target, *source);
    if (not result) {
        m_error->setText(QString::fromStdString(result.error().message()));
    }
    m_error->setVisible(not result);
}

}  // namespace sl::editor
