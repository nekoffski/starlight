#pragma once

#include <QLineEdit>

#include "starlight/core/Core.hh"

namespace sl::editor {

class NumericField final : public QLineEdit {
    Q_OBJECT

   public:
    explicit NumericField(double unitsPerPixel, QWidget* parent);
    // The binding supplies the accepted value synchronously.
    void setValue(f32 value);

   signals:
    void dragStarted();
    void valueRequested(float value, bool dragging);
    void dragCancelled();
    void dragFinished();
    void inputRejected(const QString& message);

   private:
    enum class Mode { resting, pressed, dragging, editing };
    bool event(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    QString displayText() const;
    void beginEditing();
    void finish();
    void commit();

    double m_unitsPerPixel;
    Mode m_mode{Mode::resting};
    f32 m_value{};
    double m_previousX{};
    double m_candidate{};
};

}  // namespace sl::editor
