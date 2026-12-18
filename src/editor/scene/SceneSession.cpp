#include "SceneSession.hh"

#include <algorithm>
#include <format>
#include <utility>

#include "starlight/renderer/lighting/ForwardLighting.hh"
#include "starlight/renderer/lighting/PointShadowProjection.hh"
#include "starlight/scene/RenderRequestBuilder.hh"

namespace sl::editor {
namespace {

constexpr PointLightComponent defaultPointLight{
    .intensity = 4.0f, .range = 5.0f, .castsShadows = false
};

Result<void> validateShadow(
    const PointLightComponent& light, const Mat4f& matrix
) {
    if (light.castsShadows) {
        const auto projection = PointShadowProjection::make(
            light.atPosition(Vec3f(matrix[3])),
            ForwardPointShadowSettings{}.nearPlane
        );
        if (not projection) {
            return Error::unexpected(projection.error());
        }
    }
    return {};
}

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
    const Config::Renderer& limits, Opt<SceneModelLoading> modelLoading
)
    : m_limits(limits) {
    if (modelLoading) {
        m_modelResources.emplace(std::move(*modelLoading));
    }
}

Opt<EntityView> SceneSession::selectedEntity() const {
    if (m_selection && m_selection->find<Name>()) {
        return m_selection->asReadOnly();
    }
    return {};
}

Result<void> SceneSession::selectEntity(Opt<EntityView> selection) {
    if (selection == selectedEntity()) {
        return {};
    }
    if (selection) {
        const auto live = m_scene.entitiesWith<>();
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

Result<void> SceneSession::addEntity() {
    const auto entity = m_scene.createEntity();
    if (not entity) {
        return Error::unexpected(entity.error());
    }
    const auto named = entity->add<Name>(std::format("Entity {}", m_nextName));
    if (not named) {
        log::expect(entity->destroy());
        return named;
    }
    ++m_nextName;

    m_selection = *entity;
    emit entitiesChanged();
    emit selectionChanged();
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
        case ComponentKind::transform:
            return requireMissing<Transform>(*entity);
        case ComponentKind::pointLight:
            if (const auto missing =
                    requireMissing<PointLightComponent>(*entity);
                not missing) {
                return missing;
            }
            if (m_scene.entitiesWith<Transform, PointLightComponent>().size() >=
                m_limits.maxPointLights) {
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
            if (m_scene.entitiesWith<DirectionalLightComponent>().size() >=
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
    if (const auto allowed = canAddComponent(kind); not allowed) {
        return allowed;
    }
    const Entity entity = *m_selection;
    const auto transform = entity.find<Transform>();
    if (not transform) {
        return Error::unexpected(transform.error());
    }
    Opt<TransformValues> values;
    if (kind == ComponentKind::transform ||
        (kind == ComponentKind::pointLight && not *transform)) {
        values = TransformValues{};
    }
    if (kind == ComponentKind::directionalLight) {
        m_directions.reserve(m_directions.size() + 1);
    }
    const auto added =
        editComponents(entity, values, [&](EntityWriter& writer) {
            switch (kind) {
                case ComponentKind::transform:
                    break;
                case ComponentKind::pointLight:
                    writer.add<PointLightComponent>(defaultPointLight);
                    break;
                case ComponentKind::directionalLight:
                    writer.add<DirectionalLightComponent>(DirectionalLight{});
                    break;
            }
        });
    if (added) {
        if (kind == ComponentKind::directionalLight) {
            m_directions.emplace_back(
                entity.asReadOnly(),
                DirectionalLightValues::fromLight(DirectionalLight{})
            );
        }
        emit componentsChanged();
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
    if (not m_modelResources) {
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
    return SceneModelResources::sourceFor(m_scene.resources(), model->model);
}

Result<void> SceneSession::assignModel(
    EntityView target, const ModelSource& source, ModelEdit edit
) {
    if (selectedEntity() != target) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Select the target entity first"
        );
    }
    if (not m_modelResources) {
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
    auto candidate = m_modelResources->prepare(source, m_scene.resources());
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
        const auto registered = m_scene.resources().model(candidate->key);
        if (not registered || *registered != candidate->model) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Model resource changed while resolving the source"
            );
        }
    }
    const auto transform = entity.find<Transform>();
    if (not transform) {
        return Error::unexpected(transform.error());
    }
    const auto matrix = *transform ? (*transform)->entityToWorld : Mat4f{1.0f};
    const bool hasTransform = *transform != nullptr;

    const auto valid =
        RenderRequestBuilder{}
            .addModel({.model = candidate->model, .modelToWorld = matrix})
            .build();
    if (not valid) {
        return Error::unexpected(valid.error());
    }

    const bool newResource = candidate->batch.has_value();
    if (newResource) {
        if (auto published = m_scene.addResources(std::move(*candidate->batch));
            not published) {
            return published;
        }
    }

    const auto result = editComponents(
        entity, hasTransform ? Opt<TransformValues>{} : TransformValues{},
        [&](EntityWriter& writer) {
            if (replacing) {
                writer.set(ModelComponent{candidate->model});
            } else {
                writer.add<ModelComponent>(candidate->model);
            }
        }
    );
    if (not result) {
        if (newResource) {
            const auto removed =
                m_scene.removeUnusedModelResource(candidate->key);
            log::expect(removed);
            log::expect(
                *removed,
                "New model resource must be unused after a failed transaction"
            );
        }
        return result;
    }

    if (previous && previous != candidate->model) {
        const auto previousKey = m_scene.resources().keyFor(previous);
        log::expect(previousKey);
        log::expect(m_scene.removeUnusedModelResource(*previousKey));
    }

    emit componentsChanged();
    return {};
}

Opt<TransformValues> SceneSession::transformValues(EntityView entity) const {
    const auto entry = std::ranges::find(
        m_transforms, entity, &std::pair<EntityView, TransformValues>::first
    );
    if (entry == m_transforms.end()) {
        return {};
    }
    return entry->second;
}

Result<void> SceneSession::setTransform(
    EntityView target, const TransformValues& values
) {
    if (selectedEntity() != target || not transformValues(target)) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Select an entity with a Transform"
        );
    }
    const auto result = editComponents(*m_selection, values);
    if (result) {
        emit transformChanged();
    }
    return result;
}

Result<void> SceneSession::setPointLight(
    EntityView target, const PointLightComponent& light
) {
    if (selectedEntity() != target || not target.read<PointLightComponent>()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Select an entity with a Point Light"
        );
    }
    const auto transform = target.read<Transform>();
    if (not transform) {
        return Error::unexpected(transform.error());
    }
    if (auto valid = validateShadow(light, transform->entityToWorld);
        not valid) {
        return valid;
    }

    const auto result = editComponents(
        *m_selection, {}, [&](EntityWriter& writer) { writer.set(light); }
    );
    if (result) {
        emit pointLightChanged();
    }
    return result;
}

Opt<DirectionalLightValues> SceneSession::directionalLightValues(
    EntityView entity
) const {
    const auto entry = std::ranges::find(
        m_directions, entity,
        &std::pair<EntityView, DirectionalLightValues>::first
    );
    if (entry == m_directions.end()) {
        return {};
    }
    return entry->second;
}

Result<void> SceneSession::setDirectionalLight(
    EntityView target, const DirectionalLightValues& values
) {
    const auto entry = std::ranges::find(
        m_directions, target,
        &std::pair<EntityView, DirectionalLightValues>::first
    );
    if (selectedEntity() != target || entry == m_directions.end() ||
        not target.read<DirectionalLightComponent>()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Select an entity with a Directional Light"
        );
    }

    const auto& current = entry->second;
    if (values.directionTo() != current.directionTo() ||
        values.intensity != current.intensity) {
        const DirectionalLight light{
            .directionTo = values.directionTo(), .intensity = values.intensity
        };
        const auto result =
            editComponents(*m_selection, {}, [&](EntityWriter& writer) {
                writer.set(DirectionalLightComponent{light});
            });
        if (not result) {
            return result;
        }
    }
    entry->second = values;
    emit directionalLightChanged();
    return {};
}

Result<void> SceneSession::editComponents(
    Entity entity, Opt<TransformValues> transform,
    const std::function<void(EntityWriter&)>& edit
) {
    if (not transform) {
        log::expect(bool(edit), "Component transaction requires an edit");
        return entity.transaction(edit);
    }

    const auto matrix = transform->matrix();
    if (not matrix) {
        return Error::unexpected(matrix.error());
    }

    if (const auto point = entity.read<PointLightComponent>()) {
        if (auto valid = validateShadow(*point, *matrix); not valid) {
            return valid;
        }
    }

    if (const auto model = entity.read<ModelComponent>()) {
        const auto valid =
            RenderRequestBuilder{}
                .addModel({.model = model->model, .modelToWorld = *matrix})
                .build();
        if (not valid) {
            return Error::unexpected(valid.error());
        }
    }

    const auto entry = std::ranges::find(
        m_transforms, entity.asReadOnly(),
        &std::pair<EntityView, TransformValues>::first
    );
    const bool existing = entry != m_transforms.end();
    if (not existing) {
        m_transforms.reserve(m_transforms.size() + 1);
    }

    const auto committed = entity.transaction([&](EntityWriter& writer) {
        if (existing) {
            writer.set(Transform{*matrix});
        } else {
            writer.add<Transform>(*matrix);
        }
        if (edit) {
            edit(writer);
        }
    });
    if (not committed) {
        return committed;
    }

    if (existing) {
        entry->second = *transform;
    } else {
        m_transforms.emplace_back(entity.asReadOnly(), *transform);
    }
    return {};
}

}  // namespace sl::editor
