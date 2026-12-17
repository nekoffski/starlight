#pragma once

#include <QWidget>
#include <vector>

#include "starlight/scene/Scene.hh"

class QLabel;
class QStandardItemModel;
class QTreeView;

namespace sl::editor {

class SceneSession;

class OutlinerWidget final : public QWidget {
   public:
    explicit OutlinerWidget(SceneSession& session);

   private:
    void rebuildRows();
    void showSelection();
    void updateSelectedIcon();

    SceneSession& m_session;
    QTreeView* m_view;
    QStandardItemModel* m_model;
    QLabel* m_count;
    QLabel* m_error;
    std::vector<EntityView> m_rows;
};

}  // namespace sl::editor
