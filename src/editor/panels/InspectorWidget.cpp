#include "InspectorWidget.hh"

#include <QAction>
#include <QApplication>
#include <QBrush>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>
#include <variant>

#include "ModelPickerDialog.hh"
#include "NumericField.hh"
#include "TransformRow.hh"
#include "project/ProjectAssets.hh"
#include "scene/SceneSession.hh"
#include "starlight/scene/EntityBounds.hh"

namespace sl::editor {
namespace {

class ColorSwatch final : public QPushButton {
   public:
    using QPushButton::QPushButton;
    void setColor(QColor color) {
        m_color = color;
        setAccessibleDescription("sRGB " + color.name());
        setToolTip(accessibleDescription());
        update();
    }

   private:
    void paintEvent(QPaintEvent* event) override {
        QPushButton::paintEvent(event);
        QPainter painter(this);
        painter.fillRect(rect().adjusted(3, 3, -3, -3), m_color);
    }
    QColor m_color;
};

struct ComponentAction {
    ComponentKind kind;
    QString label;
};

const std::array componentActions{
    ComponentAction{ComponentKind::transform, QStringLiteral("Transform")},
    ComponentAction{ComponentKind::boundingBox, QStringLiteral("Bounding Box")},
    ComponentAction{ComponentKind::pointLight, QStringLiteral("Point Light")},
    ComponentAction{
        ComponentKind::directionalLight, QStringLiteral("Directional Light")
    },
};

struct TransformProperty {
    const char* name;
    const char* label;
    double step;
    Vec3f TransformValues::* value;
};

constexpr std::array transformProperties{
    TransformProperty{"position", "Position", 0.05, &TransformValues::position},
    TransformProperty{
        "rotation", "Rotation °", 0.5, &TransformValues::rotationDegrees
    },
    TransformProperty{"scale", "Scale", 0.01, &TransformValues::scale},
};

struct BoundingBoxProperty {
    const char* name;
    const char* label;
    Vec3f CustomBounds::* value;
};

constexpr std::array boundingBoxProperties{
    BoundingBoxProperty{"boundsCenter%1", "Center", &CustomBounds::center},
    BoundingBoxProperty{
        "boundsHalfExtent%1", "Half extents", &CustomBounds::halfExtents
    },
};
constexpr std::array boundingBoxAxes{"X", "Y", "Z"};
constexpr double boundingBoxUnitsPerPixel = 0.02;

QColor pickerColor(Vec3f linear) {
    auto encode = [](float c) {
        return c <= 0.0031308f ? 12.92f * c
                               : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
    };
    return QColor::fromRgbF(
        encode(linear.x), encode(linear.y), encode(linear.z)
    );
}

Vec3f linearColor(QColor color) {
    auto decode = [](float c) {
        return c <= 0.04045f ? c / 12.92f
                             : std::pow((c + 0.055f) / 1.055f, 2.4f);
    };
    return {
        decode(color.redF()), decode(color.greenF()), decode(color.blueF())
    };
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

    // Item widgets own their own focus chain. Keep keyboard navigation
    // visible even when the tree's current index has not changed.
    connect(
        qApp, &QApplication::focusChanged, this,
        [this](QWidget*, QWidget* focus) {
            if (not focus ||
                not m_components->viewport()->isAncestorOf(focus)) {
                return;
            }
            for (const auto& [item, row] : m_rows) {
                if (row->isAncestorOf(focus)) {
                    m_components->scrollToItem(item);
                    return;
                }
            }
            for (const auto& row : m_scalars) {
                if (row.layout->parentWidget()->isAncestorOf(focus)) {
                    m_components->scrollToItem(row.item);
                    return;
                }
            }
        }
    );
    m_heading->installEventFilter(this);
    m_components->viewport()->installEventFilter(this);
    m_components->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    refresh();
}

void InspectorWidget::refresh() {
    // Tree widgets are retired with deleteLater. Disconnect the old binding
    // context before focus loss can submit a draft to a rebuilt section.
    m_bindings = std::make_unique<QObject>();
    m_transformStart.reset();
    m_boundingBoxStart.reset();
    if (m_picker) {
        m_picker->close();
        m_picker = nullptr;
    }
    m_scalars.clear();
    m_error->hide();
    const auto entity = m_session.selectedEntity();
    m_locked = entity == m_target && not m_rows.empty() &&
               m_rows.back().second->isLocked();
    m_target = entity;
    m_rows.clear();
    m_modelAsset = nullptr;
    m_components->clear();
    m_add->setEnabled(entity.has_value());

    if (not entity) {
        m_heading->setText(QStringLiteral("No entity selected"));
        m_heading->setToolTip({});
        m_heading->setAccessibleName({});
        return;
    }

    const auto name = entity->read<Name>();
    const auto title = name && not name->get().empty()
                           ? QString::fromStdString(name->get())
                           : QStringLiteral("Untitled Entity");
    m_heading->setToolTip(title);
    m_heading->setAccessibleName(title);
    m_heading->setText(m_heading->fontMetrics().elidedText(
        m_heading->toolTip(), Qt::ElideRight, m_heading->width()
    ));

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
        addTransformSection(*entity, *values);
    }

    if (entity->read<ModelComponent>()) {
        auto* section = addSection(*m_components, QStringLiteral("Model"));
        m_modelAsset = addProperty(*section, QStringLiteral("Asset"), {});
        refreshModelSource();

        auto* actionRow = new QTreeWidgetItem(section);
        auto* change = new QPushButton(QStringLiteral("Change…"), m_components);
        change->setObjectName(QStringLiteral("changeModel"));
        setPropertyControl(*actionRow, *change);
        connect(change, &QPushButton::clicked, m_bindings.get(), [this] {
            chooseModel(ModelEdit::replace);
        });
    }

    if (entity->read<BoundingBoxComponent>()) {
        addBoundingBoxSection(*entity);
    }
    if (entity->read<PointLightComponent>()) {
        addPointLightSection(*entity);
    }
    if (entity->read<DirectionalLightComponent>()) {
        addDirectionalLightSection(*entity);
    }

    for (int i = 0; i < m_components->topLevelItemCount(); ++i) {
        m_components->topLevelItem(i)->setExpanded(true);
    }
    reflow();
}

void InspectorWidget::refreshTransform() {
    const auto entity = m_session.selectedEntity();
    const auto values =
        entity ? m_session.transformValues(*entity) : Opt<TransformValues>{};
    if (not values) {
        return;
    }
    for (const auto& [item, row] : m_rows) {
        row->setValues(*values);
    }
}

void InspectorWidget::showError(const QString& message) {
    m_error->setText(message);
    m_error->show();
}

void InspectorWidget::report(const Result<void>& result) {
    if (result) {
        m_error->hide();
    } else {
        showError(QString::fromStdString(result.error().message()));
    }
}

void InspectorWidget::addTransformSection(
    EntityView target, const TransformValues& values
) {
    auto* section = addSection(*m_components, "Transform");
    for (const auto& property : transformProperties) {
        auto* item = new QTreeWidgetItem(section);
        item->setFirstColumnSpanned(true);
        auto* row = new TransformRow(
            property.value, property.name, property.label, property.step,
            m_components
        );
        row->setValues(values);
        row->setLocked(m_locked);
        m_rows.emplace_back(item, row);
        m_components->setItemWidget(item, 0, row);
        connect(
            row, &TransformRow::rejected, m_bindings.get(),
            [this](const QString& message) { showError(message); }
        );
        connect(
            row, &TransformRow::gestureStarted, m_bindings.get(),
            [this, target] {
                m_transformStart.reset();
                if (m_session.selectedEntity() == target) {
                    if (const auto original = target.read<Transform>()) {
                        m_transformStart = *original;
                    }
                }
            }
        );
        connect(
            row, &TransformRow::gestureCancelled, m_bindings.get(),
            [this, target] {
                if (m_transformStart && m_session.selectedEntity() == target) {
                    report(m_session.setTransformComponent(
                        target, *m_transformStart
                    ));
                }
            }
        );
        connect(row, &TransformRow::gestureFinished, m_bindings.get(), [this] {
            m_transformStart.reset();
        });
        connect(
            row, &TransformRow::requested, m_bindings.get(),
            [this, target, member = property.value](Vec3f value) {
                auto current = m_session.transformValues(target);
                if (current && m_session.selectedEntity() == target) {
                    (*current).*member = value;
                    report(m_session.setTransform(target, *current));
                }
            }
        );
    }
}

bool InspectorWidget::eventFilter(QObject* object, QEvent* event) {
    if (object == m_heading) {
        if (event->type() == QEvent::Resize &&
            not m_heading->toolTip().isEmpty()) {
            m_heading->setText(m_heading->fontMetrics().elidedText(
                m_heading->toolTip(), Qt::ElideRight, m_heading->width()
            ));
        }
        return QWidget::eventFilter(object, event);
    }
    if (event->type() == QEvent::Resize ||
        event->type() == QEvent::FontChange) {
        reflow();
    }
    return QWidget::eventFilter(object, event);
}

void InspectorWidget::reflow() {
    const int indent = 2 * m_components->indentation();
    const int width =
        std::max(0, m_components->viewport()->width() - indent - 8);
    const int caption = m_components->columnWidth(0) - indent;
    const bool narrow =
        width <
        caption + m_components->fontMetrics().horizontalAdvance("-12.34") + 18;
    for (const auto& [item, layout, label] : m_scalars) {
        layout->setDirection(
            narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight
        );
        label->setFixedWidth(narrow ? std::min(width, caption) : caption);
        item->setSizeHint(0, {0, layout->sizeHint().height() + 8});
    }
    for (const auto& [item, row] : m_rows) {
        row->reflow(width, caption);
        item->setSizeHint(0, {0, row->sizeHint().height() + 8});
    }
}

void InspectorWidget::addControl(
    QTreeWidgetItem& section, const QString& label, QWidget* control
) {
    auto* item = new QTreeWidgetItem(&section);
    item->setFirstColumnSpanned(true);
    auto* row = new QWidget(m_components);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->setSizeConstraint(QLayout::SetNoConstraint);
    auto* caption = new QLabel(label, row);
    caption->setForegroundRole(QPalette::PlaceholderText);
    caption->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    layout->addWidget(caption);
    layout->addWidget(control, 1);
    control->setAccessibleName(section.text(0) + " " + label);
    control->setFocusPolicy(Qt::StrongFocus);
    m_scalars.push_back({item, layout, caption});
    m_components->setItemWidget(item, 0, row);
}

NumericField* InspectorWidget::addNumber(
    QTreeWidgetItem& section, const QString& label, const QString& name,
    double step
) {
    auto* field = new NumericField(step, m_components);
    field->setObjectName(name);
    addControl(section, label, field);
    connect(
        field, &NumericField::inputRejected, m_bindings.get(),
        [this](const QString& message) { showError(message); }
    );
    return field;
}

void InspectorWidget::addBoundingBoxSection(EntityView target) {
    auto* section = addSection(*m_components, "Bounding Box");
    const auto& component = target.get<BoundingBoxComponent>();
    const bool usesCustomBounds =
        std::holds_alternative<CustomBounds>(component.source);
    addBoundingBoxSource(*section, target, usesCustomBounds);

    const auto localBox = EntityBounds::localBox(target);
    const bool hasBounds = localBox && not localBox->empty();
    const auto displayedBounds =
        hasBounds
            ? CustomBounds{.center = localBox->center(), .halfExtents = localBox->halfExtents()}
            : CustomBounds{};
    for (const auto& property : boundingBoxProperties) {
        for (int axis = 0; axis < int(boundingBoxAxes.size()); ++axis) {
            const auto label =
                QString(property.label) + " " + boundingBoxAxes[axis];
            if (not usesCustomBounds) {
                const auto value =
                    hasBounds ? QString::number(
                                    (displayedBounds.*property.value)[axis]
                                )
                              : QStringLiteral("—");
                addProperty(*section, label, value);
                continue;
            }

            auto* field = addNumber(
                *section, label,
                QString(property.name).arg(boundingBoxAxes[axis]),
                boundingBoxUnitsPerPixel
            );
            bindBoundingBoxField(*field, target, property.value, axis);
        }
    }
}

void InspectorWidget::addBoundingBoxSource(
    QTreeWidgetItem& section, EntityView target, bool usesCustomBounds
) {
    auto* source = new QComboBox(m_components);
    source->setObjectName("boundingBoxSource");
    const bool hasModel = target.read<ModelComponent>().has_value();
    if (hasModel || not usesCustomBounds) {
        source->addItem("Model", false);
    }
    source->addItem("Custom", true);
    source->setCurrentIndex(source->findData(usesCustomBounds));
    addControl(section, "Source", source);

    connect(
        source, &QComboBox::currentIndexChanged, m_bindings.get(),
        [this, target, source](int) {
            BoundingBoxComponent box;
            if (source->currentData().toBool()) {
                CustomBounds values;
                if (const auto localBox = EntityBounds::localBox(target);
                    localBox && not localBox->empty()) {
                    values = {
                        .center = localBox->center(),
                        .halfExtents = localBox->halfExtents()
                    };
                }
                box.source = values;
            }
            report(m_session.setBoundingBox(target, box));
        }
    );
}

void InspectorWidget::bindBoundingBoxField(
    NumericField& field, EntityView target, Vec3f CustomBounds::* member,
    int axis
) {
    const auto update = [target, &field, member, axis] {
        const auto& values =
            std::get<CustomBounds>(target.get<BoundingBoxComponent>().source);
        field.setValue((values.*member)[axis]);
    };
    connect(
        &m_session, &SceneSession::boundingBoxChanged, m_bindings.get(), update
    );
    update();

    connect(
        &field, &NumericField::dragStarted, m_bindings.get(), [this, target] {
            m_boundingBoxStart = target.get<BoundingBoxComponent>();
        }
    );
    connect(
        &field, &NumericField::dragCancelled, m_bindings.get(), [this, target] {
            if (m_boundingBoxStart) {
                report(m_session.setBoundingBox(target, *m_boundingBoxStart));
            }
            m_boundingBoxStart.reset();
        }
    );
    connect(&field, &NumericField::dragFinished, m_bindings.get(), [this] {
        m_boundingBoxStart.reset();
    });

    connect(
        &field, &NumericField::valueRequested, m_bindings.get(),
        [this, target, member, axis, update](float value, bool dragging) {
            if (dragging && member == &CustomBounds::halfExtents) {
                value = std::max(0.f, value);
            }
            auto values = std::get<CustomBounds>(
                target.get<BoundingBoxComponent>().source
            );
            (values.*member)[axis] = value;
            report(
                m_session.setBoundingBox(target, BoundingBoxComponent{values})
            );
            update();
        }
    );
}

void InspectorWidget::addPointLightSection(EntityView target) {
    auto* section = addSection(*m_components, "Point Light");
    auto* swatch = new ColorSwatch(m_components);
    swatch->setObjectName("pointColor");
    swatch->setMinimumHeight(24);
    swatch->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    addControl(*section, "Color", swatch);
    connect(swatch, &QPushButton::clicked, m_bindings.get(), [this, target] {
        chooseColor(target);
    });

    auto* intensity = addNumber(*section, "Intensity", "pointIntensity", 0.05);
    auto* range = addNumber(*section, "Range", "pointRange", 0.05);
    auto* shadows = new QCheckBox(m_components);
    shadows->setObjectName("castsShadows");
    addControl(*section, "Casts Shadows", shadows);

    auto update = [target, swatch, intensity, range, shadows] {
        const auto point = target.get<PointLightComponent>();
        swatch->setColor(pickerColor(point.color));
        intensity->setValue(point.intensity);
        range->setValue(point.range);
        const QSignalBlocker block(shadows);
        shadows->setChecked(point.castsShadows);
    };
    connect(
        &m_session, &SceneSession::pointLightChanged, m_bindings.get(), update
    );
    update();

    auto bind =
        [this, target](NumericField* field, f32 PointLightComponent::* member) {
            auto submit = [this, target, member](f32 value) {
                auto point = target.get<PointLightComponent>();
                if (member == &PointLightComponent::range && value <= 0) {
                    showError("Range must be positive");
                    return;
                }
                if (member == &PointLightComponent::intensity && value < 0) {
                    showError("Intensity must be nonnegative");
                    return;
                }
                if (point.*member == value) {
                    m_error->hide();
                    return;
                }
                point.*member = value;
                report(m_session.setPointLight(target, point));
            };
            connect(
                field, &NumericField::valueRequested, m_bindings.get(),
                [submit, member](float value, bool dragging) {
                    if (dragging && member == &PointLightComponent::intensity) {
                        value = std::max(0.f, value);
                    }
                    submit(value);
                }
            );
            connect(
                field, &NumericField::dragStarted, m_bindings.get(),
                [this, target, member] {
                    m_pointStart = target.get<PointLightComponent>().*member;
                }
            );
            connect(
                field, &NumericField::dragCancelled, m_bindings.get(),
                [this, submit] { submit(m_pointStart); }
            );
        };
    bind(intensity, &PointLightComponent::intensity);
    bind(range, &PointLightComponent::range);
    connect(
        shadows, &QCheckBox::toggled, m_bindings.get(),
        [this, target, update](bool checked) {
            auto point = target.get<PointLightComponent>();
            point.castsShadows = checked;
            const auto result = m_session.setPointLight(target, point);
            if (not result) {
                update();
            }
            report(result);
        }
    );
}

void InspectorWidget::chooseColor(EntityView target) {
    const auto original = target.get<PointLightComponent>().color;
    auto* picker = new QColorDialog(pickerColor(original), this);
    m_picker = picker;
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setOption(QColorDialog::DontUseNativeDialog);
    picker->setWindowModality(Qt::WindowModal);
    picker->setWindowTitle("Point Light Color");
    const auto initial = picker->currentColor().rgb();
    auto preview = [this, target](Vec3f color) {
        auto point = target.get<PointLightComponent>();
        if (point.color != color) {
            point.color = color;
            report(m_session.setPointLight(target, point));
        }
    };
    connect(
        picker, &QColorDialog::currentColorChanged, m_bindings.get(),
        [preview, initial, original](QColor color) {
            preview(color.rgb() == initial ? original : linearColor(color));
        }
    );
    connect(picker, &QDialog::rejected, m_bindings.get(), [preview, original] {
        preview(original);
    });
    picker->open();
}

void InspectorWidget::addDirectionalLightSection(EntityView target) {
    auto* section = addSection(*m_components, "Directional Light");
    auto* azimuth = addNumber(*section, "Azimuth °", "azimuth", 0.5);
    auto* elevation = addNumber(*section, "Elevation °", "elevation", 0.5);
    auto* intensity =
        addNumber(*section, "Intensity", "directionalIntensity", 0.05);
    auto update = [this, target, azimuth, elevation, intensity] {
        const auto values = *m_session.directionalLightValues(target);
        azimuth->setValue(values.azimuthDegrees());
        elevation->setValue(values.elevationDegrees());
        intensity->setValue(values.intensity);
    };
    connect(
        &m_session, &SceneSession::directionalLightChanged, m_bindings.get(),
        update
    );
    update();

    for (auto* field : {azimuth, elevation, intensity}) {
        connect(
            field, &NumericField::valueRequested, m_bindings.get(),
            [this, target, field, azimuth,
             intensity](float value, bool dragging) {
                auto values = *m_session.directionalLightValues(target);
                if (field == intensity) {
                    if (not dragging && value < 0) {
                        showError("Intensity must be nonnegative");
                        return;
                    }
                    values.intensity = dragging ? std::max(0.f, value) : value;
                } else {
                    const auto angle =
                        field == azimuth ? values.elevationDegrees()
                        : dragging       ? std::clamp(value, -90.f, 90.f)
                                         : value;
                    const auto result = values.setAnglesDegrees(
                        field == azimuth ? value : values.azimuthDegrees(),
                        angle
                    );
                    if (not result) {
                        report(result);
                        return;
                    }
                }
                report(m_session.setDirectionalLight(target, values));
            }
        );
        connect(
            field, &NumericField::dragStarted, m_bindings.get(),
            [this, target] {
                m_directionStart = *m_session.directionalLightValues(target);
            }
        );
        connect(
            field, &NumericField::dragCancelled, m_bindings.get(),
            [this, target, field, intensity] {
                const auto current = *m_session.directionalLightValues(target);
                auto restored = field == intensity ? current : m_directionStart;
                restored.intensity = field == intensity
                                         ? m_directionStart.intensity
                                         : current.intensity;
                report(m_session.setDirectionalLight(target, restored));
            }
        );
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
            label = asset && asset->kind == AssetKind::model
                        ? QString::fromStdString(asset->path)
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
