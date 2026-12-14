#pragma once

#include <QObject>
#include <vector>

#include "starlight/core/Config.hh"
#include "starlight/scene/Scene.hh"

namespace sl::editor {

enum class ComponentKind { transform, model, pointLight, directionalLight };

class SceneSession final : public QObject {
    Q_OBJECT

   public:
    explicit SceneSession(const Config::Renderer& limits = {});

    const Scene& scene() const { return m_scene; }
    std::vector<EntityView> entities() const {
        return m_scene.entitiesWith<>();
    }
    Opt<EntityView> selectedEntity() const;

    Result<void> selectEntity(Opt<EntityView> selection);
    Result<void> addEntity();
    Result<void> seedStarterScene(ModelRef model);
    Result<void> addStarterEnvironment(
        ModelRef platform, const Skybox& skybox,
        const DiffuseIrradiance& irradiance
    );
    Result<void> canAddComponent(ComponentKind kind) const;
    Result<void> addComponent(ComponentKind kind);

   signals:
    void entitiesChanged();
    void selectionChanged();
    void componentsChanged();

   private:
    Transform nextTransform() const;

    Scene m_scene;
    Opt<Entity> m_selection;
    ModelRef m_sample;
    Config::Renderer m_limits;
    u64 m_nextName{1};
};

}  // namespace sl::editor
