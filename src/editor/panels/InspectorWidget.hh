#pragma once

#include <QPointer>
#include <QWidget>
#include <memory>
#include <utility>
#include <vector>

#include "scene/SceneSession.hh"

class QAction;
class QLabel;
class QColorDialog;
class QBoxLayout;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace sl::editor {

class NumericField;
class TransformRow;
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

    bool eventFilter(QObject* object, QEvent* event) override;
    void reflow();
    void addTransformSection(EntityView target, const TransformValues& values);
    void addBoundingBoxSection(EntityView target);
    void addBoundingBoxSource(
        QTreeWidgetItem& section, EntityView target, bool usesCustomBounds
    );
    void bindBoundingBoxField(
        NumericField& field, EntityView target, Vec3f CustomBounds::* member,
        int axis
    );
    void addPointLightSection(EntityView target);
    void addDirectionalLightSection(EntityView target);
    void chooseColor(EntityView target);
    void addControl(
        QTreeWidgetItem& section, const QString& label, QWidget* control
    );
    NumericField* addNumber(
        QTreeWidgetItem& section, const QString& label, const QString& name,
        double step
    );
    void showError(const QString& message);
    void report(const Result<void>& result);

    struct ScalarRow {
        QTreeWidgetItem* item;
        QBoxLayout* layout;
        QLabel* label;
    };
    std::vector<ScalarRow> m_scalars;
    QPointer<QColorDialog> m_picker;
    Opt<EntityView> m_target;
    SceneSession& m_session;
    ProjectAssets& m_assets;
    QLabel* m_heading;
    QToolButton* m_add;
    QTreeWidget* m_components;
    QLabel* m_error;
    std::vector<QAction*> m_actions;
    QAction* m_addModel;
    QTreeWidgetItem* m_modelAsset{};
    std::vector<std::pair<QTreeWidgetItem*, TransformRow*>> m_rows;
    // Only one field owns the pointer grab at a time.
    Opt<Transform> m_transformStart;
    Opt<BoundingBoxComponent> m_boundingBoxStart;
    f32 m_pointStart{};
    DirectionalLightValues m_directionStart;
    bool m_locked{};

    // Disconnect edits before child widgets lose focus during teardown.
    std::unique_ptr<QObject> m_bindings;
};

}  // namespace sl::editor
