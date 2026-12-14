#pragma once

#include <QWidget>
#include <vector>

class QAction;
class QLabel;
class QToolButton;
class QTreeWidget;

namespace sl::editor {

class SceneSession;

class InspectorWidget final : public QWidget {
   public:
    explicit InspectorWidget(SceneSession& session);

   private:
    void refresh();

    SceneSession& m_session;
    QLabel* m_heading;
    QToolButton* m_add;
    QTreeWidget* m_components;
    QLabel* m_error;
    std::vector<QAction*> m_actions;
};

}  // namespace sl::editor
