#include "GizmoToolbar.hh"

#include <QButtonGroup>
#include <QToolButton>
#include <QVBoxLayout>

#include "WorkspaceIcon.hh"

namespace sl::editor {

GizmoToolbar::GizmoToolbar(QWidget* parent) : QWidget(parent) {
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(4, 4, 4, 4);
    column->setSpacing(4);

    const auto button = [&](QString label, QIcon icon) {
        auto* tool = new QToolButton(this);
        tool->setProperty("transformAction", true);
        tool->setAccessibleName(label);
        tool->setToolTip(label);
        tool->setIcon(icon);
        tool->setCheckable(true);
        tool->setFocusPolicy(Qt::StrongFocus);
        column->addWidget(tool);
        return tool;
    };

    const auto color = palette().color(QPalette::Text);
    const auto drawMove = [](QPainter& p) {
        p.drawLine(1, 8, 15, 8);
        p.drawLine(8, 1, 8, 15);
        for (int i = 0; i < 4; i++) {
            p.drawPolyline(QPolygonF{{5, 4}, {8, 1}, {11, 4}});
            p.translate(16, 0);
            p.rotate(90);
        }
    };

    const auto drawRotate = [](QPainter& p) {
        p.drawArc(2, 2, 12, 12, 45 * 16, 285 * 16);
        p.drawPolyline(QPolygonF{{7, 4}, {13, 4}, {13, 0}});
    };

    const auto drawScale = [](QPainter& p) {
        p.drawRect(1, 9, 6, 6);
        p.drawLine(7, 9, 14, 2);
        p.drawPolyline(QPolygonF{{8, 2}, {14, 2}, {14, 8}});
    };

    const auto drawGlobe = [](QPainter& p) {
        p.drawEllipse(1, 1, 14, 14);
        p.drawEllipse(5, 1, 6, 14);
        p.drawLine(1, 8, 15, 8);
    };

    const auto drawAxes = [](QPainter& p) {
        p.drawLine(4, 12, 1, 5);
        p.drawLine(4, 12, 12, 15);
        p.drawLine(4, 12, 13, 3);
        p.drawEllipse(12, 2, 3, 3);
    };

    auto* group = new QButtonGroup(this);
    auto* move = button(tr("Move"), WorkspaceIcon::draw(color, drawMove));
    auto* rotate = button(tr("Rotate"), WorkspaceIcon::draw(color, drawRotate));
    auto* scale = button(tr("Scale"), WorkspaceIcon::draw(color, drawScale));
    group->addButton(move, int(GizmoMode::move));
    group->addButton(rotate, int(GizmoMode::rotate));
    group->addButton(scale, int(GizmoMode::scale));
    move->setChecked(true);

    const auto globe = WorkspaceIcon::draw(color, drawGlobe);
    const auto axes = WorkspaceIcon::draw(color, drawAxes);
    auto* local = button(tr("World"), globe);
    column->addStretch();

    const auto refresh = [scale, local, globe, axes] {
        const bool useLocal = scale->isChecked() || local->isChecked();
        local->setEnabled(not scale->isChecked());
        local->setIcon(useLocal ? axes : globe);
        local->setAccessibleName(useLocal ? tr("Local") : tr("World"));
        local->setToolTip(useLocal ? tr("Local axes") : tr("World axes"));
    };

    connect(
        group, &QButtonGroup::idToggled, this,
        [this, refresh](int id, bool checked) {
            if (checked) {
                refresh();
                emit modeChanged(static_cast<GizmoMode>(id));
            }
        }
    );

    connect(local, &QToolButton::toggled, this, [this, refresh](bool enabled) {
        refresh();
        emit spaceChanged(enabled ? GizmoSpace::local : GizmoSpace::world);
    });

    refresh();
}

}  // namespace sl::editor
