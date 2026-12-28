#pragma once

#include <QObject>
#include <QScopedValueRollback>
#include <initializer_list>
#include <kcore/Concepts.hh>
#include <memory>
#include <utility>
#include <variant>
#include <vector>

#include "SceneAssetLoadContext.hh"
#include "models/ModelSource.hh"
#include "starlight/core/Config.hh"
#include "starlight/core/Core.hh"
#include "starlight/scene/DirectionalLightValues.hh"
#include "starlight/scene/Scene.hh"
#include "starlight/scene/TransformValues.hh"

namespace sl::editor {

using SkyboxSource = std::variant<AssetGuid, Str>;

enum class ComponentKind {
    transform,
    pointLight,
    directionalLight,
    boundingBox
};

class SceneSession;

// The session outlives this exclusive edit. Dropping the edit rolls it back.
class TransformPreview final {
    friend class SceneSession;

   public:
    TransformPreview(TransformPreview&& other) noexcept
        : m_session(std::exchange(other.m_session, nullptr)) {}
    ~TransformPreview();

    Result<void> update(const TransformValues& values);
    void commit();

   private:
    explicit TransformPreview(SceneSession& session) : m_session(&session) {}

    SceneSession* m_session;
};

class SceneSession final : public QObject {
    Q_OBJECT

    friend class SceneDocument;
    friend class TransformPreview;

    struct Preview {
        Transform original;
        TransformValues start;
    };

    struct PreparedScene {
        std::unique_ptr<Scene> scene;
        u64 nextEntityNumber;
    };

    enum class ModelEdit { add, replace };

    struct SpatialComponents {
        static SpatialComponents fromEntity(EntityView entity);
        Result<void> ensureTransform();

        Opt<Transform> transform;
        ModelRef model;
        Opt<PointLightComponent> pointLight;
    };

   public:
    explicit SceneSession(
        f32 pointShadowNearPlane, const Config::Renderer& limits = {},
        Opt<SceneAssetLoadContext> assetLoadContext = {}
    );

    // The returned scene reference remains valid until the next scene
    // replacement.
    const Scene& scene() const { return *m_scene; }
    u64 revision() const { return m_revision; }
    std::vector<EntityView> entities() const {
        return scene().entitiesWith<>();
    }
    Opt<EntityView> selectedEntity() const;

    Result<void> selectEntity(Opt<EntityView> selection);
    void focusSelection();
    Result<void> addEntity();

    Result<void> canAddComponent(ComponentKind kind) const;
    Result<void> addComponent(ComponentKind kind);

    Result<void> canAddModel() const;
    Result<void> addModel(EntityView target, const ModelSource& source);
    Result<void> setModel(EntityView target, const ModelSource& source);
    Opt<ModelSource> modelSource(EntityView entity) const;

    Opt<SkyboxSource> skyboxSource() const;
    bool canSetSkybox() const;
    Result<void> setSkybox(const AssetGuid& guid, u64 expectedRevision);
    Result<void> clearSkybox();

    Opt<TransformValues> transformValues(EntityView entity) const;
    Result<TransformPreview> beginTransformPreview(EntityView target);
    Result<void> setTransform(EntityView target, const TransformValues& values);
    Result<void> setTransformComponent(
        EntityView target, const Transform& transform
    );

    Result<void> setBoundingBox(
        EntityView target, const BoundingBoxComponent& box
    );

    Result<void> setPointLight(
        EntityView target, const PointLightComponent& light
    );
    Opt<DirectionalLightValues> directionalLightValues(EntityView entity) const;
    Result<void> setDirectionalLight(
        EntityView target, const DirectionalLightValues& values
    );

   signals:
    void sceneEdited();
    void skyboxChanged();
    void entitiesChanged();
    void selectionChanged();
    void focusRequested(Vec3f position);
    void componentsChanged();
    void transformChanged();
    void boundingBoxChanged();
    void pointLightChanged();
    void directionalLightChanged();

   private:
    Result<PreparedScene> prepareReplacement(std::unique_ptr<Scene> candidate);

    // The document commits its association before observers see the new scene.
    template <kc::Callable<void()> Commit, kc::Callable<void()> Notify>
    void publishReplacement(
        PreparedScene prepared, Commit&& commitDocument, Notify&& notifyDocument
    ) {
        log::expect(canReplaceScene());
        const QScopedValueRollback publishing(m_publishingReplacement, true);

        m_selection.reset();
        m_scene = std::move(prepared.scene);
        m_nextEntityNumber = prepared.nextEntityNumber;
        ++m_revision;
        commitDocument();

        emit entitiesChanged();
        emit selectionChanged();
        emit skyboxChanged();
        notifyDocument();
    }

    Result<void> assignModel(
        EntityView target, const ModelSource& source, ModelEdit edit
    );

    Result<EnvironmentTarget> prepareEnvironment(const AssetGuid& guid) const;
    Result<void> publishEnvironment(EnvironmentTarget target);
    Result<void> canSerializeScene() const;
    Result<void> writeTransform(const Transform& transform);
    void finishPreview(bool commit);

    Result<void> canEdit() const;
    Result<void> canReplaceScene() const;

    void notifyEdited(
        std::initializer_list<void (SceneSession::*)()> notifications
    );
    Result<void> validateSpatialComponents(
        const SpatialComponents& components
    ) const;

    std::unique_ptr<Scene> m_scene{std::make_unique<Scene>()};
    u64 m_revision{};
    bool m_preparingResources{};
    bool m_notifyingEdit{};
    bool m_publishingReplacement{};
    Opt<Entity> m_selection;
    Opt<Preview> m_preview;
    Config::Renderer m_limits;
    f32 m_pointShadowNearPlane;
    Opt<SceneAssetLoadContext> m_assetLoadContext;
    u64 m_nextEntityNumber{1};
};

}  // namespace sl::editor
