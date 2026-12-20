#pragma once

#include <QWidget>
#include <array>

#include "starlight/scene/TransformValues.hh"

class QGridLayout;
class QLabel;
class QToolButton;

namespace sl::editor {
class NumericField;

class TransformRow final : public QWidget {
    Q_OBJECT
   public:
    using Property = Vec3f TransformValues::*;
    TransformRow(
        Property property, const QString& name, const QString& label,
        double step, QWidget* parent
    );
    void setValues(const TransformValues& values);
    void reflow(int width, int captionWidth);
    bool isLocked() const;
    void setLocked(bool locked);

   signals:
    void requested(Vec3f value);
    void gestureStarted();
    void gestureCancelled();
    void gestureFinished();
    void rejected(const QString& message);

   private:
    void edit(int axis, f32 value, bool dragging);

    Property m_property;
    QGridLayout* m_grid;
    QLabel* m_caption;
    std::array<QLabel*, 3> m_axes;
    std::array<NumericField*, 3> m_fields;
    QWidget* m_actions;
    QToolButton* m_lock{};
    QToolButton* m_reset;
    Vec3f m_value{};
    Vec3f m_start{};
};
}  // namespace sl::editor
