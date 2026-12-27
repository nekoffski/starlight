#pragma once

#include <QWidget>

#include "GizmoLayout.hh"

namespace sl::editor {

class GizmoToolbar final : public QWidget {
    Q_OBJECT

   public:
    explicit GizmoToolbar(QWidget* parent = nullptr);

   signals:
    void modeChanged(GizmoMode mode);
    void spaceChanged(GizmoSpace space);
};

}  // namespace sl::editor
