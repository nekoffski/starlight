#include "panels/NumericField.hh"

#include <gtest/gtest.h>

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

namespace sl::editor {
namespace {
TEST(NumericField, DistinguishesTextFromFineDragAndCancellation) {
    QWidget window;
    NumericField field(0.05, &window);
    NumericField next(1, &window);
    next.move(0, 40);
    window.show();
    window.activateWindow();
    next.setFocus();
    QApplication::processEvents();

    int requests = 0;
    int errors = 0;
    int finishes = 0;
    float value = 1.2345678f;
    float original = value;
    field.setValue(value);
    QObject::connect(&field, &NumericField::dragStarted, &field, [&] {
        original = value;
    });
    QObject::connect(
        &field, &NumericField::valueRequested, &field, [&](float v, bool) {
            ++requests;
            value = v;
            field.setValue(v);
        }
    );
    QObject::connect(&field, &NumericField::dragCancelled, &field, [&] {
        value = original;
        field.setValue(value);
    });
    QObject::connect(&field, &NumericField::dragFinished, &field, [&] {
        ++finishes;
    });
    QObject::connect(&field, &NumericField::inputRejected, &field, [&] {
        ++errors;
    });

    auto mouse = [&](QEvent::Type type, int x,
                     Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QPointF pos(x, 5);
        QMouseEvent event(
            type, pos, field.mapToGlobal(pos),
            type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
            type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
            modifiers
        );
        QApplication::sendEvent(&field, &event);
    };
    auto key = [&](int code) {
        QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier);
        QApplication::sendEvent(&field, &event);
    };
    mouse(QEvent::MouseButtonPress, 2);
    mouse(QEvent::MouseMove, 3);
    mouse(QEvent::MouseButtonRelease, 3);
    EXPECT_EQ(field.selectedText().toFloat(), value);
    key(Qt::Key_Return);
    QWheelEvent wheel(
        {}, {}, {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
        false
    );
    QApplication::sendEvent(&field, &wheel);
    EXPECT_EQ(requests, 0);

    key(Qt::Key_Shift);
    mouse(QEvent::MouseButtonPress, 2);
    mouse(QEvent::MouseMove, 102);
    EXPECT_FLOAT_EQ(value, original + 5);
    mouse(QEvent::MouseMove, 202, Qt::ShiftModifier);
    EXPECT_FLOAT_EQ(value, original + 5.5f);
    key(Qt::Key_Escape);
    mouse(QEvent::MouseButtonRelease, 202);
    EXPECT_EQ(value, original);
    EXPECT_EQ(finishes, 1);
    mouse(QEvent::MouseButtonPress, 2);
    mouse(QEvent::MouseMove, 302);
    mouse(QEvent::MouseButtonRelease, 302);
    EXPECT_EQ(finishes, 2);
    EXPECT_EQ(requests, 3);

    next.setFocus();
    QKeyEvent back(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
    QApplication::sendEvent(&next, &back);
    ASSERT_TRUE(field.hasFocus());
    QApplication::clipboard()->setText("1.2345678e-6");
    field.paste();
    field.setValue(value);
    key(Qt::Key_Return);
    EXPECT_EQ(value, 1.2345678e-6f);
    key(Qt::Key_Return);
    field.insert("42");
    key(Qt::Key_Escape);
    EXPECT_EQ(value, 1.2345678e-6f);
    key(Qt::Key_Return);
    field.insert("inf");
    key(Qt::Key_Return);
    EXPECT_EQ(errors, 1);
    EXPECT_EQ(requests, 4);
}
}  // namespace
}  // namespace sl::editor
