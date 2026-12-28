#include "SceneSession.hh"

#include <QScopedValueRollback>
#include <algorithm>
#include <charconv>
#include <format>
#include <functional>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <variant>

#include "SceneModelResolver.hh"
#include "starlight/renderer/core/TransformParameters.hh"
#include "starlight/renderer/lighting/PointShadowProjection.hh"
#include "starlight/scene/RenderRequestBuilder.hh"
#include "starlight/scene/SceneResourceLoader.hh"

namespace sl::editor {
namespace {

constexpr std::string_view entityNamePrefix = "Entity ";

constexpr PointLightComponent defaultPointLight{
    .intensity = 4.0f, .range = 5.0f, .castsShadows = false
};

template <typename T>
Result<void> requireMissing(EntityView entity) {
    const auto component = entity.find<T>();
    if (not component) {
        return Error::unexpected(component.error());
    }
    if (*component) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Component already attached"
        );
    }
    return {};
}

}  // namespace

SceneSession::SceneSession(
    f32 pointShadowNearPlane, const Config::Renderer& limits,
    Opt<SceneAssetLoadContext> assetLoadContext
)
    : m_limits(limits),
      m_pointShadowNearPlane(pointShadowNearPlane),
      m_assetLoadContext(std::move(assetLoadContext)) {}

Opt<EntityView> SceneSession::selectedEntity() const {
    if (m_selection && m_selection->find<Name>()) {
        return m_selection->asReadOnly();
    }
    return {};
}

Result<void> SceneSession::selectEntity(Opt<EntityView> selection) {
    if (const auto allowed = canEdit(); not allowed) {
        return allowed;
    }
    if (selection == selectedEntity()) {
        return {};
    }
    if (selection) {
        const auto live = m_scene->entitiesWith<>();
        const auto selected =
            std::ranges::find(live, *selection, &Entity::asReadOnly);
        if (selected == live.end()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Entity is no longer in this scene"
            );
        }
        m_selection = *selected;
    } else {
        m_selection.reset();
    }
    emit selectionChanged();
    return {};
}

void SceneSession::focusSelection() {
    const auto entity = selectedEntity();
    if (not entity) {
        return;
    }

    if (const auto transform = entity->read<Transform>()) {
        emit focusRequested(Vec3f{transform->entityToWorld()[3]});
    }
}

Result<void> SceneSession::addEntity() {
    if (const auto allowed = canEdit(); not allowed) {
        return allowed;
    }

    const auto entity = m_scene->createEntity();
    if (not entity) {
        return Error::unexpected(entity.error());
    }

    const auto names = m_scene->entitiesWith<Name>();
    auto name = std::format("{}{}", entityNamePrefix, m_nextEntityNumber);
    while (std::ranges::any_of(names, [&](const Entity& named) {
        return named.get<Name>().get() == name;
    })) {
        if (++m_nextEntityNumber == 0) {
            m_nextEntityNumber = 1;
        }
        name = std::format("{}{}", entityNamePrefix, m_nextEntityNumber);
    }
    const auto named = entity->add<Name>(name);
    if (not named) {
        log::expect(entity->destroy());
        return named;
    }
    if (++m_nextEntityNumber == 0) {
        m_nextEntityNumber = 1;
    }

    m_selection = *entity;
    notifyEdited(
        {&SceneSession::entitiesChanged, &SceneSession::selectionChanged}
    );
    return {};
}

Result<void> SceneSession::canAddComponent(ComponentKind kind) const {
    const auto entity = selectedEntity();
    if (not entity) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Select an entity first"
        );
    }
    switch (kind) {
        case ComponentKind::boundingBox:
            return requireMissing<BoundingBoxComponent>(*entity);
        case ComponentKind::transform:
            return requireMissing<Transform>(*entity);
        case ComponentKind::pointLight:
            if (const auto missing =
                    requireMissing<PointLightComponent>(*entity);
                not missing) {
                return missing;
            }
            if (m_scene->entitiesWith<Transform, PointLightComponent>()
                    .size() >= m_limits.maxPointLights) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument, "Point light limit reached"
                );
            }
            return {};
        case ComponentKind::directionalLight:
            if (const auto missing =
                    requireMissing<DirectionalLightComponent>(*entity);
                not missing) {
                return missing;
            }
            if (m_scene->entitiesWith<DirectionalLightComponent>().size() >=
                m_limits.maxDirectionalLights) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Directional light limit reached"
                );
            }
            return {};
    }
    std::unreachable();
}

Result<void> SceneSession::addComponent(ComponentKind kind) {
    if (const auto allowed = canEdit(); not allowed) {
        return allowed;
    }
    if (const auto allowed = canAddComponent(kind); not allowed) {
        return allowed;
    }

    const Entity entity = *m_selection;
    if (kind == ComponentKind::directionalLight) {
        const auto added =
            entity.add<DirectionalLightComponent>(DirectionalLight{});
        if (added) {
            notifyEdited({&SceneSession::componentsChanged});
        }
        return added;
    }

    auto components = SpatialComponents::fromEntity(entity.asReadOnly());
    const bool addTransform = not components.transform;
    if (const auto ready = components.ensureTransform(); not ready) {
        return ready;
    }
    if (kind == ComponentKind::pointLight) {
        components.pointLight = defaultPointLight;
    }
    if (const auto valid = validateSpatialComponents(components); not valid) {
        return valid;
    }

    const auto added = entity.transaction([&](EntityWriter& writer) {
        if (addTransform) {
            writer.add<Transform>(*components.transform);
        }
        if (kind == ComponentKind::pointLight) {
            writer.add<PointLightComponent>(*components.pointLight);
        }
        if (kind == ComponentKind::boundingBox) {
            writer.add<BoundingBoxComponent>(CustomBounds{});
        }
    });
    if (added) {
        notifyEdited({&SceneSession::componentsChanged});
    }
    return added;
}

Result<void> SceneSession::canAddModel() const {
    const auto selected = selectedEntity();
    if (not selected) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Select an entity first"
        );
    }
    if (not m_assetLoadContext) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Rendering backend unavailable"
        );
    }
    return requireMissing<ModelComponent>(*selected);
}

Result<void> SceneSession::addModel(
    EntityView target, const ModelSource& source
) {
    return assignModel(target, source, ModelEdit::add);
}

Result<void> SceneSession::setModel(
    EntityView target, const ModelSource& source
) {
    return assignModel(target, source, ModelEdit::replace);
}

Opt<ModelSource> SceneSession::modelSource(EntityView entity) const {
    const auto model = entity.read<ModelComponent>();
    if (not model) {
        return {};
    }
    return SceneModelResolver::sourceFor(m_scene->resources(), model->model);
}

Result<void> SceneSession::assignModel(
    EntityView target, const ModelSource& source, ModelEdit edit
) {
    if (const auto allowed = canEdit(); not allowed) {
        return allowed;
    }
    if (selectedEntity() != target) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Select the target entity first"
        );
    }
    if (not m_assetLoadContext) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Rendering backend unavailable"
        );
    }
    const auto existing = target.find<ModelComponent>();
    if (not existing) {
        return Error::unexpected(existing.error());
    }
    const bool replacing = edit == ModelEdit::replace;
    if (replacing != bool(*existing)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            replacing ? "Model component is missing"
                      : "Model component already attached"
        );
    }
    const ModelRef previous = *existing ? (*existing)->model : ModelRef{};
    if (m_preparingResources) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Resource loading is in progress"
        );
    }
    const QScopedValueRollback preparing(m_preparingResources, true);
    auto candidate = SceneModelResolver{*m_assetLoadContext}.prepare(
        source, m_scene->resources()
    );
    if (not candidate) {
        return Error::unexpected(candidate.error());
    }

    // The asset lookup can invoke callbacks that edit the scene or selection.
    if (selectedEntity() != target) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Entity selection changed while loading the model"
        );
    }
    const Entity entity = *m_selection;
    const auto current = entity.find<ModelComponent>();
    if (not current) {
        return Error::unexpected(current.error());
    }
    const auto currentModel = *current ? (*current)->model : ModelRef{};
    if (currentModel != previous) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Model assignment changed while loading"
        );
    }
    if (not candidate->batch) {
        const auto registered = m_scene->resources().model(candidate->key);
        if (not registered || *registered != candidate->model) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Model resource changed while resolving the source"
            );
        }
    }
    if (currentModel == candidate->model) {
        return {};
    }

    auto components = SpatialComponents::fromEntity(entity.asReadOnly());
    const bool addTransform = not components.transform;
    if (const auto ready = components.ensureTransform(); not ready) {
        return ready;
    }
    components.model = candidate->model;
    if (const auto valid = validateSpatialComponents(components); not valid) {
        return valid;
    }

    const bool newResource = candidate->batch.has_value();
    if (newResource) {
        if (auto published =
                m_scene->addResources(std::move(*candidate->batch));
            not published) {
            return published;
        }
    }

    const auto result = entity.transaction([&](EntityWriter& writer) {
        if (addTransform) {
            writer.add<Transform>(*components.transform);
        }
        if (replacing) {
            writer.set(ModelComponent{components.model});
        } else {
            writer.add<ModelComponent>(components.model);
        }
    });
    if (not result) {
        if (newResource) {
            const auto removed =
                m_scene->removeUnusedModelResource(candidate->key);
            log::expect(removed);
            log::expect(
                *removed,
                "New model resource must be unused after a failed transaction"
            );
        }
        return result;
    }

    if (previous && previous != candidate->model) {
        const auto previousKey = m_scene->resources().keyFor(previous);
        log::expect(previousKey);
        log::expect(m_scene->removeUnusedModelResource(*previousKey));
    }

    notifyEdited({&SceneSession::componentsChanged});
    return {};
}

Opt<SkyboxSource> SceneSession::skyboxSource() const {
    const auto* sky = std::get_if<Skybox>(&m_scene->background());
    if (not sky) {
        return {};
    }
    const auto& resources = m_scene->resources();
    const auto key = resources.keyFor(*sky);
    if (not key) {
        return {};
    }
    const auto& description = resources.descriptions().at(*key);
    if (const auto* project =
            std::get_if<PanoramaAssetResource>(&description)) {
        return SkyboxSource{project->guid};
    }
    return SkyboxSource{std::get<PanoramaResource>(description).path};
}

bool SceneSession::canSetSkybox() const {
    return m_assetLoadContext && m_assetLoadContext->lookup;
}

Result<EnvironmentTarget> SceneSession::prepareEnvironment(
    const AssetGuid& guid
) const {
    const auto& resources = m_scene->resources();
    if (const auto existingKey = resources.findPanoramaKey(guid)) {
        const auto resolved =
            m_assetLoadContext->lookup(guid, AssetKind::panorama);
        if (not resolved) {
            return Error::unexpected(resolved.error());
        }
        return *existingKey;
    }

    auto key = resources.availableKey("project/" + guid.text());
    SceneResourceLoader loader{
        m_assetLoadContext->assets, std::cref(m_assetLoadContext->lookup)
    };
    auto batch = loader.load(
        {{key, PanoramaAssetResource{guid, m_assetLoadContext->skyShaderPath}}},
        resources
    );
    if (not batch) {
        return Error::unexpected(batch.error());
    }
    return PreparedEnvironment{std::move(key), std::move(*batch)};
}

Result<void> SceneSession::setSkybox(
    const AssetGuid& guid, u64 expectedRevision
) {
    if (auto allowed = canEdit(); not allowed) {
        return allowed;
    }
    if (m_preparingResources || expectedRevision != m_revision) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene changed while choosing the skybox"
        );
    }
    if (skyboxSource() == SkyboxSource{guid}) {
        return {};
    }
    if (not canSetSkybox()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Skybox loading unavailable"
        );
    }

    const QScopedValueRollback preparing(m_preparingResources, true);
    auto target = prepareEnvironment(guid);
    if (not target) {
        return Error::unexpected(target.error());
    }
    if (expectedRevision != m_revision) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene changed while loading the skybox"
        );
    }
    return publishEnvironment(std::move(*target));
}

Result<void> SceneSession::clearSkybox() {
    if (auto allowed = canEdit(); not allowed) {
        return allowed;
    }
    if (m_preparingResources) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Resource loading is in progress"
        );
    }
    return publishEnvironment(ClearBackground{});
}

Result<void> SceneSession::publishEnvironment(EnvironmentTarget target) {
    auto changed = m_scene->replaceEnvironment(
        std::move(target), DisplacedEnvironment::retireUnusedProjectPanorama
    );
    if (not changed) {
        return Error::unexpected(changed.error());
    }
    if (*changed) {
        notifyEdited({&SceneSession::skyboxChanged});
    }
    return {};
}

Opt<TransformValues> SceneSession::transformValues(EntityView entity) const {
    const auto transform = entity.read<Transform>();
    if (not transform) {
        return {};
    }
    if (transform->authoredValues()) {
        return transform->authoredValues();
    }
    const auto derived =
        TransformValues::fromMatrix(transform->entityToWorld());
    if (not derived) {
        return {};
    }
    return *derived;
}

Result<void> SceneSession::setTransform(
    EntityView target, const TransformValues& values
) {
    if (const auto allowed = canEdit(); not allowed) {
        return allowed;
    }

    const auto current = transformValues(target);
    if (selectedEntity() != target || not current) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Select an entity with a Transform"
        );
    }
    if (*current == values) {
        return {};
    }

    const auto transform = Transform::fromValues(values);
    if (not transform) {
        return Error::unexpected(transform.error());
    }
    return setTransformComponent(target, *transform);
}

Result<void> SceneSession::setTransformComponent(
    EntityView target, const Transform& transform
) {
    if (const auto allowed = canEdit(); not allowed) {
        return allowed;
    }

    const auto current = target.read<Transform>();
    if (selectedEntity() != target || not current) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Select an entity with a Transform"
        );
    }
    if (*current == transform) {
        return {};
    }

    auto result = writeTransform(transform);
    if (result) {
        notifyEdited({&SceneSession::transformChanged});
    }
    return result;
}

Result<void> SceneSession::writeTransform(const Transform& transform) {
    auto components = SpatialComponents::fromEntity(m_selection->asReadOnly());
    components.transform = transform;
    if (const auto valid = validateSpatialComponents(components); not valid) {
        return valid;
    }

    return m_selection->set(transform);
}

Result<void> SceneSession::setBoundingBox(
    EntityView target, const BoundingBoxComponent& box
) {
    if (const auto allowed = canEdit(); not allowed) {
        return allowed;
    }

    const auto current = target.read<BoundingBoxComponent>();
    if (selectedEntity() != target || not current) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Select an entity with a Bounding Box"
        );
    }

    const bool usesModelBounds =
        std::holds_alternative<ModelBounds>(box.source);
    if (usesModelBounds && not target.read<ModelComponent>()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Model bounds require a model"
        );
    }
    if (*current == box) {
        return {};
    }

    const auto result = m_selection->set(box);
    if (not result) {
        return result;
    }

    const bool sourceChanged = current->source.index() != box.source.index();
    if (sourceChanged) {
        notifyEdited({&SceneSession::componentsChanged});
    } else {
        notifyEdited({&SceneSession::boundingBoxChanged});
    }
    return {};
}

Result<void> SceneSession::setPointLight(
    EntityView target, const PointLightComponent& light
) {
    if (const auto allowed = canEdit(); not allowed) {
        return allowed;
    }

    const auto current = target.read<PointLightComponent>();
    if (selectedEntity() != target || not current) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Select an entity with a Point Light"
        );
    }
    if (*current == light) {
        return {};
    }

    auto components = SpatialComponents::fromEntity(target);
    components.pointLight = light;
    if (const auto valid = validateSpatialComponents(components); not valid) {
        return valid;
    }

    const auto result = m_selection->set(light);
    if (result) {
        notifyEdited({&SceneSession::pointLightChanged});
    }
    return result;
}

Opt<DirectionalLightValues> SceneSession::directionalLightValues(
    EntityView entity
) const {
    const auto component = entity.read<DirectionalLightComponent>();
    return component ? Opt<DirectionalLightValues>{component->values()}
                     : std::nullopt;
}

Result<void> SceneSession::setDirectionalLight(
    EntityView target, const DirectionalLightValues& values
) {
    if (const auto allowed = canEdit(); not allowed) {
        return allowed;
    }

    const auto current = directionalLightValues(target);
    if (selectedEntity() != target || not current) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Select an entity with a Directional Light"
        );
    }
    if (*current == values) {
        return {};
    }

    const auto result = m_selection->set(DirectionalLightComponent{values});
    if (result) {
        notifyEdited({&SceneSession::directionalLightChanged});
    }
    return result;
}

SceneSession::SpatialComponents SceneSession::SpatialComponents::fromEntity(
    EntityView entity
) {
    const auto transform = entity.find<Transform>();
    const auto model = entity.find<ModelComponent>();
    const auto point = entity.find<PointLightComponent>();
    log::expect(transform);
    log::expect(model);
    log::expect(point);

    return {
        .transform = *transform ? Opt<Transform>{**transform} : std::nullopt,
        .model = *model ? (*model)->model : ModelRef{},
        .pointLight = *point ? Opt<PointLightComponent>{**point} : std::nullopt
    };
}

Result<void> SceneSession::SpatialComponents::ensureTransform() {
    if (not transform) {
        const auto identity = Transform::fromValues({});
        if (not identity) {
            return Error::unexpected(identity.error());
        }
        transform = *identity;
    }
    return {};
}

Result<void> SceneSession::validateSpatialComponents(
    const SpatialComponents& components
) const {
    if (not components.transform) {
        if (components.model || components.pointLight) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "{} requires a Transform",
                components.model ? "Model" : "Point Light"
            );
        }
        return {};
    }

    const auto& transform = *components.transform;
    if (not transform.authoredValues()) {
        const auto editable =
            TransformValues::fromMatrix(transform.entityToWorld());
        if (not editable) {
            return Error::unexpected(editable.error());
        }
    }
    const auto& matrix = transform.entityToWorld();
    if (const auto valid = TransformParameters::fromModelToWorld(matrix);
        not valid) {
        return Error::unexpected(valid.error());
    }

    if (components.pointLight && components.pointLight->castsShadows) {
        const auto projection = PointShadowProjection::make(
            components.pointLight->atPosition(Vec3f(matrix[3])),
            m_pointShadowNearPlane
        );
        if (not projection) {
            return Error::unexpected(projection.error());
        }
    }

    if (components.model) {
        const auto valid =
            RenderRequestBuilder{}
                .addModel({.model = components.model, .modelToWorld = matrix})
                .build();
        if (not valid) {
            return Error::unexpected(valid.error());
        }
    }

    return {};
}

Result<SceneSession::PreparedScene> SceneSession::prepareReplacement(
    std::unique_ptr<Scene> candidate
) {
    if (const auto allowed = canReplaceScene(); not allowed) {
        return Error::unexpected(allowed.error());
    }

    std::set<u64> usedEntityNumbers;
    size_t index = 0;
    for (const auto& entity : std::as_const(*candidate).entitiesWith<>()) {
        const auto name = entity.read<Name>();
        const auto label =
            name ? name->get() : std::format("Entity at index {}", index);
        ++index;

        const auto valid =
            validateSpatialComponents(SpatialComponents::fromEntity(entity));
        if (not valid) {
            return Error::unexpected(
                valid.error().code(), "Entity '{}': {}", label,
                valid.error().message()
            );
        }

        if (name && name->get().starts_with(entityNamePrefix)) {
            const auto& text = name->get();
            constexpr size_t prefixSize = entityNamePrefix.size();
            u64 number = 0;
            const auto parsed = std::from_chars(
                text.data() + prefixSize, text.data() + text.size(), number
            );
            if (parsed.ec == std::errc{} &&
                parsed.ptr == text.data() + text.size()) {
                usedEntityNumbers.insert(number);
            }
        }
    }

    const bool exceedsLightLimits =
        candidate->entitiesWith<PointLightComponent>().size() >
            m_limits.maxPointLights ||
        candidate->entitiesWith<DirectionalLightComponent>().size() >
            m_limits.maxDirectionalLights;
    if (exceedsLightLimits) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Scene exceeds editor light limits"
        );
    }

    if (const auto* skybox = std::get_if<Skybox>(&candidate->background())) {
        if (const auto background = skybox->snapshot(); not background) {
            return Error::unexpected(background.error());
        }
    }

    u64 nextEntityNumber =
        usedEntityNumbers.empty() ? 1 : *usedEntityNumbers.rbegin() + 1;
    if (nextEntityNumber == 0) {
        nextEntityNumber = 1;
        while (usedEntityNumbers.contains(nextEntityNumber)) {
            ++nextEntityNumber;
        }
    }
    return PreparedScene{std::move(candidate), nextEntityNumber};
}

Result<void> SceneSession::canSerializeScene() const {
    if (m_preview) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Finish the transform drag first"
        );
    }
    return {};
}

Result<TransformPreview> SceneSession::beginTransformPreview(
    EntityView target
) {
    if (const auto ready = canReplaceScene(); not ready) {
        return Error::unexpected(ready.error());
    }

    const auto values = transformValues(target);
    if (selectedEntity() != target || not values) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Select an editable transform"
        );
    }

    m_preview = Preview{.original = target.get<Transform>(), .start = *values};
    return TransformPreview{*this};
}

TransformPreview::~TransformPreview() {
    if (m_session) {
        m_session->finishPreview(false);
    }
}

void TransformPreview::commit() {
    if (m_session) {
        std::exchange(m_session, nullptr)->finishPreview(true);
    }
}

Result<void> TransformPreview::update(const TransformValues& values) {
    auto* session = m_session;
    if (not session || session->m_notifyingEdit) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Inactive or busy transform preview"
        );
    }

    const auto& preview = *session->m_preview;
    const auto candidate = values == preview.start
                               ? Result<Transform>{preview.original}
                               : Transform::fromValues(values);
    if (not candidate) {
        return Error::unexpected(candidate.error());
    }
    if (*candidate == session->m_selection->get<Transform>()) {
        return {};
    }

    const auto written = session->writeTransform(*candidate);
    if (written) {
        const QScopedValueRollback notifying(session->m_notifyingEdit, true);
        emit session->transformChanged();
    }
    return written;
}

void SceneSession::finishPreview(bool commit) {
    const auto& original = m_preview->original;
    const bool changed = m_selection->get<Transform>() != original;
    if (changed && not commit) {
        log::expect(m_selection->set(original));
        const QScopedValueRollback notifying(m_notifyingEdit, true);
        emit transformChanged();
    }

    m_preview.reset();
    if (changed && commit) {
        notifyEdited({&SceneSession::transformChanged});
    }
}

Result<void> SceneSession::canEdit() const {
    if (m_preview) {
        return canSerializeScene();
    }
    if (m_publishingReplacement) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Scene replacement is in progress"
        );
    }
    return {};
}

Result<void> SceneSession::canReplaceScene() const {
    if (m_preview || m_preparingResources || m_notifyingEdit ||
        m_publishingReplacement) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Scene editing is in progress"
        );
    }
    return {};
}

void SceneSession::notifyEdited(
    std::initializer_list<void (SceneSession::*)()> notifications
) {
    ++m_revision;
    const QScopedValueRollback notifying(m_notifyingEdit, true);
    for (const auto notification : notifications) {
        (this->*notification)();
    }
    emit sceneEdited();
}

}  // namespace sl::editor
