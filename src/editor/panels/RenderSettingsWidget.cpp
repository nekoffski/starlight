#include "RenderSettingsWidget.hh"

#include <QCheckBox>
#include <QComboBox>
#include <QFontMetrics>
#include <QFormLayout>
#include <QLabel>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>

#include "EditorRenderResources.hh"
#include "NumericField.hh"
#include "RenderPreferences.hh"
#include "RenderSettings.hh"

namespace sl::editor {
namespace {

void setChecked(QCheckBox& field, bool value) {
    const QSignalBlocker blocked{field};
    field.setChecked(value);
}

void setResolution(QComboBox& field, u32 value) {
    const QSignalBlocker blocked{field};
    field.setCurrentIndex(field.findData(value));
}

}  // namespace

RenderSettingsWidget::RenderSettingsWidget(
    EditorRenderResources* resources, RenderPreferences& preferences,
    QWidget* parent
)
    : QWidget(parent), m_resources(resources), m_preferences(preferences) {
    setObjectName("renderSettingsPanel");

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    m_warning = new QLabel(this);
    m_warning->setObjectName("renderSettingsWarning");
    m_warning->setWordWrap(true);
    m_warning->setTextFormat(Qt::PlainText);
    m_warning->setContentsMargins(8, 4, 8, 0);
    m_warning->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(m_warning);

    m_error = new QLabel(this);
    m_error->setObjectName("renderSettingsError");
    m_error->setProperty("editorError", true);
    m_error->setWordWrap(true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->setContentsMargins(8, 4, 8, 0);
    m_error->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_error->hide();
    layout->addWidget(m_error);

    auto* scroll = new QScrollArea(this);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    m_controls = new QWidget(scroll);
    auto* controls = new QVBoxLayout(m_controls);
    controls->setContentsMargins(0, 0, 0, 4);
    controls->setSpacing(4);

    buildOutput(*controls);
    buildBloom(*controls);
    buildShadows(*controls);
    buildDebug(*controls);
    controls->addStretch();

    scroll->setWidget(m_controls);
    layout->addWidget(scroll, 1);

    refresh();
}

QFormLayout& RenderSettingsWidget::addSection(
    QVBoxLayout& layout, const QString& title
) {
    auto* heading = new QToolButton(m_controls);
    heading->setProperty("renderSection", true);
    heading->setText(title);
    heading->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    heading->setArrowType(Qt::DownArrow);
    heading->setCheckable(true);
    heading->setChecked(true);
    heading->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    heading->setFocusPolicy(Qt::StrongFocus);
    layout.addWidget(heading);

    auto* body = new QWidget(m_controls);
    auto* form = new QFormLayout(body);
    form->setContentsMargins(8, 0, 8, 4);
    form->setSpacing(4);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout.addWidget(body);

    connect(
        heading, &QToolButton::toggled, body, [heading, body](bool expanded) {
            heading->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
            body->setVisible(expanded);
        }
    );
    return *form;
}

void RenderSettingsWidget::addRow(
    QFormLayout& form, const QString& label, QWidget& field
) {
    form.addRow(label, &field);

    auto& propertyLabel = *static_cast<QLabel*>(form.labelForField(&field));
    propertyLabel.setProperty("renderProperty", true);
    propertyLabel.setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    // Use the longest property label to align fields across sections.
    propertyLabel.setMinimumWidth(
        propertyLabel.fontMetrics().horizontalAdvance(
            QStringLiteral("Shadow distance")
        ) +
        4
    );
    field.setAccessibleName(label);
}

void RenderSettingsWidget::setFieldEnabled(QWidget& field, bool enabled) {
    field.setEnabled(enabled);
    auto& form = *qobject_cast<QFormLayout*>(field.parentWidget()->layout());
    if (auto* label = form.labelForField(&field)) {
        label->setEnabled(enabled);
    }
}

QCheckBox* RenderSettingsWidget::addToggle(
    QFormLayout& form, const FieldBinding<bool>& binding
) {
    auto* field = new QCheckBox(form.parentWidget());
    field->setObjectName(binding.objectName);
    field->setFocusPolicy(Qt::StrongFocus);
    addRow(form, binding.label, *field);

    if (not m_resources) {
        return field;
    }

    connect(
        field, &QCheckBox::toggled, this,
        [this, member = binding.member](bool checked) {
            auto candidate = m_resources->settings();
            candidate.*member = checked;
            applyEdit(candidate, EditMode::commit);
        }
    );
    return field;
}

NumericField* RenderSettingsWidget::addNumber(
    QFormLayout& form, const FieldBinding<f32>& binding, double unitsPerPixel
) {
    auto* field = new NumericField(unitsPerPixel, form.parentWidget());
    field->setObjectName(binding.objectName);
    addRow(form, binding.label, *field);

    if (not m_resources) {
        return field;
    }

    connect(
        field, &NumericField::valueRequested, this,
        [this, member = binding.member](f32 value, bool dragging) {
            auto candidate = m_resources->settings();
            candidate.*member = value;
            applyEdit(
                candidate, dragging ? EditMode::preview : EditMode::commit
            );
        }
    );

    connect(
        field, &NumericField::dragStarted, this,
        [this, member = binding.member] {
            m_dragStartValue = m_resources->settings().*member;
        }
    );
    connect(
        field, &NumericField::dragCancelled, this,
        [this, member = binding.member] {
            if (m_dragStartValue) {
                auto candidate = m_resources->settings();
                candidate.*member = *m_dragStartValue;
                m_dragStartValue.reset();
                applyEdit(candidate, EditMode::preview);
            }
        }
    );
    connect(
        field, &NumericField::dragFinished, this,
        [this, member = binding.member] {
            if (m_dragStartValue &&
                m_resources->settings().*member != *m_dragStartValue) {
                m_preferences.save(m_resources->settings());
                refresh();
            }
            m_dragStartValue.reset();
        }
    );

    connect(
        field, &NumericField::inputRejected, this,
        &RenderSettingsWidget::reportError
    );
    return field;
}

QComboBox* RenderSettingsWidget::addResolution(
    QFormLayout& form, const FieldBinding<u32>& binding,
    std::span<const u32> choices
) {
    auto* field = new QComboBox(form.parentWidget());
    field->setObjectName(binding.objectName);
    for (const auto size : choices) {
        field->addItem(QStringLiteral("%1 px").arg(size), size);
    }
    addRow(form, binding.label, *field);

    if (not m_resources) {
        return field;
    }

    connect(
        field, &QComboBox::currentIndexChanged, this,
        [this, field, member = binding.member](int index) {
            if (index >= 0) {
                auto candidate = m_resources->settings();
                candidate.*member = field->itemData(index).toUInt();
                applyEdit(candidate, EditMode::commit);
            }
        }
    );
    return field;
}

void RenderSettingsWidget::buildOutput(QVBoxLayout& layout) {
    auto& form = addSection(layout, QStringLiteral("Output"));
    m_hdr = addToggle(
        form, {.label = QStringLiteral("HDR"),
               .objectName = "hdrEnabled",
               .member = &RenderSettings::hdrEnabled}
    );

    m_toneMappingOperator =
        new QLabel(QStringLiteral("PBR Neutral"), form.parentWidget());
    m_toneMappingOperator->setToolTip(
        QStringLiteral("Khronos PBR Neutral tone mapping")
    );
    addRow(form, QStringLiteral("Tone mapping"), *m_toneMappingOperator);
    m_toneMappingOperator->setAccessibleName(
        QStringLiteral("Khronos PBR Neutral tone mapping")
    );

    m_exposure = addNumber(
        form,
        {.label = QStringLiteral("Exposure ×"),
         .objectName = "exposure",
         .member = &RenderSettings::exposure},
        0.01
    );
}

void RenderSettingsWidget::buildBloom(QVBoxLayout& layout) {
    auto& form = addSection(layout, QStringLiteral("Bloom"));
    m_bloom = addToggle(
        form, {.label = QStringLiteral("Enabled"),
               .objectName = "bloomEnabled",
               .member = &RenderSettings::bloomEnabled}
    );
    m_bloom->setAccessibleName(QStringLiteral("Bloom enabled"));

    m_bloomStrength = addNumber(
        form,
        {.label = QStringLiteral("Intensity"),
         .objectName = "bloomStrength",
         .member = &RenderSettings::bloomStrength},
        0.005
    );
}

void RenderSettingsWidget::buildShadows(QVBoxLayout& layout) {
    auto& form = addSection(layout, QStringLiteral("Shadows"));
    m_shadows = addToggle(
        form, {.label = QStringLiteral("Enabled"),
               .objectName = "shadowsEnabled",
               .member = &RenderSettings::shadowsEnabled}
    );
    m_shadows->setAccessibleName(QStringLiteral("Shadows enabled"));

    auto& directional =
        addSection(layout, QStringLiteral("Directional shadows"));
    m_directionalResolution = addResolution(
        directional,
        {.label = QStringLiteral("Resolution"),
         .objectName = "directionalResolution",
         .member = &RenderSettings::directionalResolution},
        RenderSettings::directionalResolutions
    );
    m_shadowDistance = addNumber(
        directional,
        {.label = QStringLiteral("Shadow distance"),
         .objectName = "shadowDistance",
         .member = &RenderSettings::shadowDistance},
        0.1
    );
    m_casterReach = addNumber(
        directional,
        {.label = QStringLiteral("Caster reach"),
         .objectName = "casterReach",
         .member = &RenderSettings::casterReach},
        0.1
    );

    auto& point = addSection(layout, QStringLiteral("Point shadows"));
    m_pointShadows = addToggle(
        point, {.label = QStringLiteral("Enabled"),
                .objectName = "pointShadowsEnabled",
                .member = &RenderSettings::pointShadowsEnabled}
    );
    m_pointShadows->setAccessibleName(QStringLiteral("Point shadows enabled"));
    m_pointResolution = addResolution(
        point,
        {.label = QStringLiteral("Face resolution"),
         .objectName = "pointResolution",
         .member = &RenderSettings::pointResolution},
        RenderSettings::pointResolutions
    );
    m_pointReceiverBias = addNumber(
        point,
        {.label = QStringLiteral("Receiver bias"),
         .objectName = "pointReceiverBias",
         .member = &RenderSettings::pointReceiverBias},
        0.0001
    );
}

void RenderSettingsWidget::buildDebug(QVBoxLayout& layout) {
    auto& form = addSection(layout, QStringLiteral("Debug"));
    m_boundingBoxes = addToggle(
        form, {.label = QStringLiteral("Bounding boxes"),
               .objectName = "boundingBoxesEnabled",
               .member = &RenderSettings::boundingBoxesEnabled}
    );
}

void RenderSettingsWidget::applyEdit(
    const RenderSettings& candidate, EditMode mode
) {
    const bool changed = candidate != m_resources->settings();
    const auto applied = m_resources->apply(candidate);
    reportError(
        applied ? QString{} : QString::fromStdString(applied.error().message())
    );
    if (applied && changed && mode == EditMode::commit) {
        m_preferences.save(m_resources->settings());
    }
    refresh();
}

void RenderSettingsWidget::refresh() {
    const auto settings =
        m_resources ? m_resources->settings() : RenderSettings{};
    setChecked(*m_hdr, settings.hdrEnabled);
    m_exposure->setValue(settings.exposure);

    setChecked(*m_bloom, settings.bloomEnabled);
    m_bloomStrength->setValue(settings.bloomStrength);

    setChecked(*m_shadows, settings.shadowsEnabled);
    setResolution(*m_directionalResolution, settings.directionalResolution);
    m_shadowDistance->setValue(settings.shadowDistance);
    m_casterReach->setValue(settings.casterReach);

    setChecked(*m_pointShadows, settings.pointShadowsEnabled);
    setResolution(*m_pointResolution, settings.pointResolution);
    m_pointReceiverBias->setValue(settings.pointReceiverBias);

    setChecked(*m_boundingBoxes, settings.boundingBoxesEnabled);

    refreshWarning();

    const bool bloomAvailable =
        m_resources && m_resources->bloomDiagnostic().empty();
    const bool bloomEditable = settings.hdrEnabled && bloomAvailable;
    const bool pointShadowsEditable =
        settings.shadowsEnabled && settings.pointShadowsEnabled;
    m_controls->setEnabled(m_resources != nullptr);

    setFieldEnabled(*m_toneMappingOperator, settings.hdrEnabled);
    setFieldEnabled(*m_exposure, settings.hdrEnabled);
    setFieldEnabled(*m_bloom, bloomEditable);
    setFieldEnabled(*m_bloomStrength, bloomEditable && settings.bloomEnabled);

    setFieldEnabled(*m_directionalResolution, settings.shadowsEnabled);
    setFieldEnabled(*m_shadowDistance, settings.shadowsEnabled);
    setFieldEnabled(*m_casterReach, settings.shadowsEnabled);

    setFieldEnabled(*m_pointShadows, settings.shadowsEnabled);
    setFieldEnabled(*m_pointResolution, pointShadowsEditable);
    setFieldEnabled(*m_pointReceiverBias, pointShadowsEditable);
}

void RenderSettingsWidget::refreshWarning() {
    auto warning = m_preferences.warning();
    const auto appendWarning = [&](const QString& message) {
        if (not warning.isEmpty()) {
            warning += "\n";
        }
        warning += message;
    };

    if (not m_resources) {
        appendWarning(QStringLiteral(
            "Render settings unavailable. The editor render path could not be "
            "initialized."
        ));
    } else if (not m_resources->bloomDiagnostic().empty()) {
        appendWarning(
            QStringLiteral("Bloom unavailable. %1")
                .arg(QString::fromStdString(m_resources->bloomDiagnostic()))
        );
    }

    m_warning->setText(warning);
    m_warning->setToolTip(warning);
    m_warning->setVisible(not warning.isEmpty());
}

void RenderSettingsWidget::reportError(const QString& message) {
    m_error->setText(message);
    m_error->setToolTip(message);
    m_error->setVisible(not message.isEmpty());
}

}  // namespace sl::editor
