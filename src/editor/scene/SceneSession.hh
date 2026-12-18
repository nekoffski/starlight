#pragma once

#include <QObject>
#include <functional>
#include <utility>
#include <vector>

#include "DirectionalLightValues.hh"
#include "SceneModelResources.hh"
#include "TransformValues.hh"
#include "models/ModelSource.hh"
#include "starlight/core/Config.hh"
#include "starlight/scene/Scene.hh"

namespace sl::editor {

enum class ComponentKind { transform, pointLight, directionalLight };

class SceneSession final : public QObject {
    Q_OBJECT

   public:
    explicit SceneSession(
        const Config::Renderer& limits = {},
        Opt<SceneModelLoading> modelLoading = {}
    );

    const Scene& scene() const { return m_scene; }
    std::vector<EntityView> entities() const {
        return m_scene.entitiesWith<>();
    }
    Opt<EntityView> selectedEntity() const;

    Result<void> selectEntity(Opt<EntityView> selection);
    Result<void> addEntity();

    Result<void> canAddComponent(ComponentKind kind) const;
    Result<void> addComponent(ComponentKind kind);

    Result<void> canAddModel() const;
    Result<void> addModel(EntityView target, const ModelSource& source);
    Result<void> setModel(EntityView target, const ModelSource& source);
    Opt<ModelSource> modelSource(EntityView entity) const;

    Opt<TransformValues> transformValues(EntityView entity) const;
    Result<void> setTransform(EntityView target, const TransformValues& values);

    Result<void> setPointLight(
        EntityView target, const PointLightComponent& light
    );
    Opt<DirectionalLightValues> directionalLightValues(EntityView entity) const;
    Result<void> setDirectionalLight(
        EntityView target, const DirectionalLightValues& values
    );

   signals:
    void entitiesChanged();
    void selectionChanged();
    void componentsChanged();
    void transformChanged();
    void pointLightChanged();
    void directionalLightChanged();

   private:
    enum class ModelEdit { add, replace };

    Result<void> assignModel(
        EntityView target, const ModelSource& source, ModelEdit edit
    );
    Result<void> editComponents(
        Entity entity, Opt<TransformValues> transform,
        const std::function<void(EntityWriter&)>& edit = {}
    );

    Scene m_scene;
    std::vector<std::pair<EntityView, TransformValues>> m_transforms;
    std::vector<std::pair<EntityView, DirectionalLightValues>> m_directions;
    Opt<Entity> m_selection;
    Config::Renderer m_limits;
    Opt<SceneModelResources> m_modelResources;
    u64 m_nextName{1};
};

}  // namespace sl::editor
