#pragma once

#include <QWidget>
#include <vector>

#include "scene/TransformValues.hh"

class QAction;
class QLabel;
class QLineEdit;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace sl::editor {

class SceneSession;
class ProjectAssets;

class InspectorWidget final : public QWidget {
   public:
    explicit InspectorWidget(SceneSession& session, ProjectAssets& assets);

   private:
    enum class ModelEdit { add, replace };

    void refresh();
    void refreshModelSource();
    void refreshTransform();
    void chooseModel(ModelEdit edit);

    struct TransformField {
        QLineEdit* input;
        Vec3f TransformValues::* property;
        int axis;
    };

    SceneSession& m_session;
    ProjectAssets& m_assets;
    QLabel* m_heading;
    QToolButton* m_add;
    QTreeWidget* m_components;
    QLabel* m_error;
    std::vector<QAction*> m_actions;
    QAction* m_addModel;
    QTreeWidgetItem* m_modelAsset{};
    std::vector<TransformField> m_transformFields;
    bool m_refreshing{false};
};

}  // namespace sl::editor
