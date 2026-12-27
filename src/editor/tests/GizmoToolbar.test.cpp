#include "viewport/GizmoToolbar.hh"

#include <gtest/gtest.h>

#include <QApplication>
#include <QKeyEvent>
#include <QToolButton>

namespace sl::editor {

TEST(GizmoToolbar, RestoresWorldAndLocalSelectionAfterScale) {
    GizmoToolbar toolbar;
    auto tools = toolbar.findChildren<QToolButton*>();
    ASSERT_EQ(tools.size(), 4);
    for (auto* tool : tools) {
        EXPECT_FALSE(tool->accessibleName().isEmpty());
        EXPECT_FALSE(tool->icon().isNull());
    }

    const auto activate = [](QToolButton* tool) {
        for (auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent key(type, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(tool, &key);
        }
    };

    GizmoMode mode = GizmoMode::move;
    QObject::connect(
        &toolbar, &GizmoToolbar::modeChanged,
        [&](GizmoMode value) { mode = value; }
    );

    tools[1]->setChecked(true);
    EXPECT_EQ(mode, GizmoMode::rotate);

    activate(tools[2]);
    EXPECT_EQ(mode, GizmoMode::scale);
    EXPECT_TRUE(tools[2]->isChecked());
    EXPECT_FALSE(tools[3]->isEnabled());

    activate(tools[1]);
    EXPECT_TRUE(tools[3]->isEnabled());
    EXPECT_FALSE(tools[3]->isChecked());

    activate(tools[3]);
    activate(tools[2]);
    activate(tools[0]);
    EXPECT_TRUE(tools[3]->isChecked());
}

}  // namespace sl::editor
