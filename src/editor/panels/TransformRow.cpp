#include "TransformRow.hh"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <algorithm>
#include <cmath>
#include <limits>

#include "NumericField.hh"
#include "WorkspaceIcon.hh"

namespace sl::editor {
namespace {
constexpr int gap = 4;
QToolButton* action(
    QWidget* parent, const QString& name, const QString& description
) {
    auto* button = new QToolButton(parent);
    button->setProperty("transformAction", true);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setFixedSize(24, 24);
    button->setObjectName(name);
    button->setAccessibleName(description);
    button->setToolTip(description);
    return button;
}
}  // namespace

TransformRow::TransformRow(
    Property property, const QString& name, const QString& label, double step,
    QWidget* parent
)
    : QWidget(parent),
      m_property(property),
      m_grid(new QGridLayout(this)),
      m_caption(new QLabel(label, this)) {
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setSpacing(gap);
    m_grid->setSizeConstraint(QLayout::SetNoConstraint);
    m_caption->setForegroundRole(QPalette::PlaceholderText);
    m_caption->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    for (int axis = 0; axis < 3; ++axis) {
        const auto letter = QStringLiteral("XYZ").mid(axis, 1);
        m_axes[axis] = new QLabel(letter, this);
        auto* field = new NumericField(step, this);
        m_fields[axis] = field;
        field->setObjectName(name + letter);
        field->setAccessibleName(label + " " + letter);
        connect(field, &NumericField::dragStarted, this, [this] {
            m_start = m_value;
            emit gestureStarted();
        });
        connect(
            field, &NumericField::dragCancelled, this,
            &TransformRow::gestureCancelled
        );
        connect(
            field, &NumericField::dragFinished, this,
            &TransformRow::gestureFinished
        );
        connect(
            field, &NumericField::valueRequested, this,
            [this, axis](float value, bool dragging) {
                edit(axis, value, dragging);
            }
        );
        connect(
            field, &NumericField::inputRejected, this, &TransformRow::rejected
        );
    }

    m_actions = new QWidget(this);
    auto* buttons = new QHBoxLayout(m_actions);
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(gap);
    const auto color = palette().color(QPalette::Text);
    if (property == &TransformValues::scale) {
        m_lock = action(this, "scaleLock", "Lock scale proportions");
        buttons->addWidget(m_lock);
        m_lock->setCheckable(true);
        auto updateIcon = [this, color](bool locked) {
            m_lock->setIcon(WorkspaceIcon::draw(color, [locked](QPainter& p) {
                p.drawRoundedRect(QRectF(3, 7, 10, 7), 1, 1);
                p.drawArc(QRectF(5, 1.5, 6, 7), 0, 180 * 16);
                p.drawLine(5, 5, 5, 7);
                if (locked) {
                    p.drawLine(11, 5, 11, 7);
                }
            }));
        };
        connect(m_lock, &QToolButton::toggled, this, updateIcon);
        updateIcon(false);
    }

    m_reset = action(this, name + "Reset", "Reset " + label);
    buttons->addWidget(m_reset);
    m_actions->setFixedWidth(2 * m_reset->width() + gap);
    buttons->setAlignment(Qt::AlignRight);
    m_reset->setIcon(WorkspaceIcon::draw(color, [](QPainter& p) {
        p.drawArc(QRectF(2.5, 2.5, 11, 11), 180 * 16, 285 * 16);
        p.drawPolyline(QPolygonF{{2, 2}, {2, 6}, {6, 6}});
    }));
    connect(m_reset, &QToolButton::clicked, this, [this] {
        emit requested(TransformValues{}.*m_property);
    });
}

bool TransformRow::isLocked() const { return m_lock && m_lock->isChecked(); }
void TransformRow::setLocked(bool locked) {
    if (m_lock) {
        m_lock->setChecked(locked);
    }
}

void TransformRow::setValues(const TransformValues& values) {
    m_value = values.*m_property;
    for (int axis = 0; axis < 3; ++axis) {
        m_fields[axis]->setValue(m_value[axis]);
    }
}

void TransformRow::edit(int axis, f32 value, bool dragging) {
    auto candidate = m_value;
    if (isLocked()) {
        const auto base = dragging ? m_start : m_value;
        const double ratio = static_cast<double>(value) / base[axis];
        for (int i = 0; i < 3; ++i) {
            const auto scaled = base[i] * ratio;
            if (std::abs(scaled) > std::numeric_limits<f32>::max()) {
                emit rejected("Proportional scale is too large");
                return;
            }
            candidate[i] = static_cast<f32>(scaled);
        }
    }
    candidate[axis] = value;
    emit requested(candidate);
}

void TransformRow::reflow(int width, int captionWidth) {
    const int numberWidth = fontMetrics().horizontalAdvance("-12.34") + 14;
    const int axisWidth =
        fontMetrics().horizontalAdvance("X") + gap + numberWidth;
    const int axesWidth = 3 * axisWidth + 2 * gap;
    const int actionsWidth = 2 * (m_reset->width() + gap);
    const bool inlineFields =
        width >= captionWidth + gap + axesWidth + actionsWidth;
    const bool stacked = width < axesWidth;

    while (auto* item = m_grid->takeAt(0)) {
        delete item;
    }
    for (int i = 0; i < m_grid->columnCount(); ++i) {
        m_grid->setColumnStretch(i, 0);
        m_grid->setColumnMinimumWidth(i, 0);
    }
    m_caption->setFixedWidth(
        std::min(
            captionWidth,
            std::max(m_caption->sizeHint().width(), width - actionsWidth)
        )
    );
    m_grid->addWidget(m_caption, 0, 0, 1, inlineFields ? 1 : 6, Qt::AlignLeft);
    for (int axis = 0; axis < 3; ++axis) {
        const int row = inlineFields ? 0 : stacked ? axis + 1 : 1;
        const int col = stacked ? 0 : 2 * axis + int(inlineFields);
        m_grid->addWidget(m_axes[axis], row, col);
        m_grid->addWidget(m_fields[axis], row, col + 1, 1, stacked ? -1 : 1);
        m_grid->setColumnStretch(col + 1, 1);
    }
    m_grid->addWidget(
        m_actions, 0, inlineFields ? 7 : 0, 1, inlineFields ? 1 : 6,
        Qt::AlignRight
    );
}
}  // namespace sl::editor
