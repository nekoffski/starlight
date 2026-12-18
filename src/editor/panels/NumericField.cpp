#include "NumericField.hh"

#include <QApplication>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <cmath>
#include <limits>

namespace sl::editor {
namespace {
QString exact(f32 value) {
    return QString::number(value, 'g', std::numeric_limits<f32>::max_digits10);
}
}  // namespace

NumericField::NumericField(double unitsPerPixel, QWidget* parent)
    : QLineEdit(parent), m_unitsPerPixel(unitsPerPixel) {
    setProperty("numericField", true);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    finish();
}

void NumericField::setValue(f32 value) {
    m_value = value;
    setToolTip(QStringLiteral(
                   "%1 — Drag horizontally, hold Shift for fine adjustment, or "
                   "click to type"
    )
                   .arg(exact(value)));
    if (m_mode == Mode::editing && isModified()) {
        return;
    }
    setText(m_mode == Mode::editing ? exact(value) : displayText());
    setCursorPosition(0);
}

QString NumericField::displayText() const {
    // Reduce significant digits before a narrow field hides the exponent.
    constexpr int horizontalInsets = 14;
    for (int precision = 6; precision > 1; --precision) {
        const auto candidate = QString::number(m_value, 'g', precision);
        if (fontMetrics().horizontalAdvance(candidate) <=
            width() - horizontalInsets) {
            return candidate;
        }
    }
    return QString::number(m_value, 'g', 1);
}

void NumericField::resizeEvent(QResizeEvent* event) {
    QLineEdit::resizeEvent(event);
    if (m_mode != Mode::editing) {
        setText(displayText());
        setCursorPosition(0);
    }
}

void NumericField::beginEditing() {
    m_mode = Mode::editing;
    setCursor(Qt::IBeamCursor);
    setText(exact(m_value));
    // Keep the sign visible for long round-trip values.
    const int length = text().size();
    setSelection(length, -length);
}

void NumericField::finish() {
    const bool dragged = m_mode == Mode::dragging;
    m_mode = Mode::resting;
    setCursor(Qt::SizeHorCursor);
    setValue(m_value);
    if (dragged) {
        emit dragFinished();
    }
}

void NumericField::commit() {
    bool ok = false;
    const auto value = text().toFloat(&ok);
    if (not ok || not std::isfinite(value)) {
        emit inputRejected(QStringLiteral("Enter a finite number"));
    } else if (value != m_value) {
        emit valueRequested(value, false);
    }
    finish();
}

bool NumericField::event(QEvent* event) {
    if ((event->type() == QEvent::UngrabMouse ||
         event->type() == QEvent::Hide ||
         event->type() == QEvent::WindowDeactivate) &&
        (m_mode == Mode::dragging || m_mode == Mode::pressed)) {
        finish();
    }
    return QLineEdit::event(event);
}

void NumericField::mousePressEvent(QMouseEvent* event) {
    if (m_mode == Mode::editing || event->button() != Qt::LeftButton) {
        QLineEdit::mousePressEvent(event);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    m_mode = Mode::pressed;
    m_previousX = event->globalPosition().x();
}

void NumericField::mouseMoveEvent(QMouseEvent* event) {
    if (m_mode == Mode::editing) {
        QLineEdit::mouseMoveEvent(event);
        return;
    }
    const auto x = event->globalPosition().x();
    const auto delta = x - m_previousX;
    if (m_mode == Mode::pressed &&
        std::abs(delta) >= QApplication::startDragDistance()) {
        m_mode = Mode::dragging;
        m_candidate = m_value;
        emit dragStarted();
    }
    if (m_mode == Mode::dragging) {
        m_previousX = x;
        m_candidate +=
            delta * m_unitsPerPixel *
            (event->modifiers().testFlag(Qt::ShiftModifier) ? 0.1 : 1.0);
        if (std::abs(m_candidate) <= std::numeric_limits<f32>::max() &&
            static_cast<f32>(m_candidate) != m_value) {
            emit valueRequested(static_cast<f32>(m_candidate), true);
        }
    }
}

void NumericField::mouseReleaseEvent(QMouseEvent* event) {
    if (m_mode == Mode::editing) {
        QLineEdit::mouseReleaseEvent(event);
    } else if (event->button() == Qt::LeftButton) {
        if (m_mode == Mode::pressed) {
            beginEditing();
        } else {
            finish();
        }
    }
}

void NumericField::keyPressEvent(QKeyEvent* event) {
    const auto key = event->key();
    if (key == Qt::Key_Escape) {
        if (m_mode == Mode::dragging) {
            emit dragCancelled();
        }
        finish();
        return;
    }
    if (m_mode == Mode::pressed || m_mode == Mode::dragging) {
        return;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        if (m_mode == Mode::editing || text() != displayText()) {
            commit();
        } else {
            beginEditing();
        }
        return;
    }
    if (m_mode == Mode::resting && key == Qt::Key_Shift) {
        return;
    }
    if (m_mode == Mode::resting) {
        beginEditing();
    }
    QLineEdit::keyPressEvent(event);
}

void NumericField::focusInEvent(QFocusEvent* event) {
    QLineEdit::focusInEvent(event);
    if (event->reason() != Qt::MouseFocusReason && m_mode == Mode::resting) {
        beginEditing();
    }
}

void NumericField::focusOutEvent(QFocusEvent* event) {
    if (m_mode == Mode::editing && isModified()) {
        commit();
    } else {
        finish();
    }
    QLineEdit::focusOutEvent(event);
}
}  // namespace sl::editor
