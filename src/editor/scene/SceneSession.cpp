#include "SceneSession.hh"

#include <algorithm>
#include <format>
#include <kcore/Functional.hh>
#include <set>
#include <utility>

namespace sl::editor {
namespace {

constexpr f32 markerSpacing = 1.5f;
constexpr DirectionalLight starterLight{
    .directionTo = {-0.8f, 0.95f, 0.45f}, .intensity = 1.7f
};
constexpr PointLightComponent defaultPointLight{
    .intensity = 4.0f, .range = 5.0f, .castsShadows = false
};

Transform transformAt(f32 x) {
    Transform transform;
    transform.entityToWorld[3].x = x;
    return transform;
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

SceneSession::SceneSession(const Config::Renderer& limits) : m_limits(limits) {}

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

Result<void> SceneSession::seedStarterScene(ModelRef model) {
    if (m_sample || m_scene.entitiesWith<DirectionalLightComponent>().size() >=
                        m_limits.maxDirectionalLights) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Cannot add the starter scene"
        );
    }
    const auto transform = transformAt(-markerSpacing / 2.0f);
    const auto marker = m_scene.addModel(model, transform.entityToWorld);
    if (not marker) {
        return Error::unexpected(marker.error());
    }
    KCORE_NAMED_DEFER(rollbackMarker) { log::expect(marker->destroy()); };
    if (const auto named = marker->add<Name>("Trail Marker"); not named) {
        return named;
    }

    const auto light = m_scene.addDirectionalLight(starterLight);
    if (not light) {
        return Error::unexpected(light.error());
    }
    KCORE_NAMED_DEFER(rollbackLight) { log::expect(light->destroy()); };
    if (const auto named = light->add<Name>("Directional Light"); not named) {
        return named;
    }

    rollbackLight.dismiss();
    rollbackMarker.dismiss();
    m_sample = std::move(model);
    m_selection = *marker;
    emit entitiesChanged();
    emit selectionChanged();
    return {};
}

Result<void> SceneSession::addStarterEnvironment(
    ModelRef platform, const Skybox& skybox, const DiffuseIrradiance& irradiance
) {
    if (const auto valid = irradiance.validate(); not valid) {
        return valid;
    }
    const auto stage = m_scene.addModel(std::move(platform));
    if (not stage) {
        return Error::unexpected(stage.error());
    }
    KCORE_NAMED_DEFER(rollbackStage) { log::expect(stage->destroy()); };
    if (const auto named = stage->add<Name>("Trail Platform"); not named) {
        return named;
    }
    if (const auto background = m_scene.setSkybox(skybox); not background) {
        return background;
    }
    log::expect(m_scene.setDiffuseIrradiance(irradiance));
    rollbackStage.dismiss();
    emit entitiesChanged();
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
        case ComponentKind::model:
            if (not m_sample) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Trail Marker asset unavailable"
                );
            }
            return requireMissing<ModelComponent>(*entity);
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
    const auto added = entity.transaction([&](EntityWriter& writer) {
        switch (kind) {
            case ComponentKind::transform:
                writer.add<Transform>(nextTransform());
                break;
            case ComponentKind::model:
            case ComponentKind::pointLight:
                if (not *transform) {
                    writer.add<Transform>(nextTransform());
                }
                if (kind == ComponentKind::model) {
                    writer.add<ModelComponent>(m_sample);
                } else {
                    writer.add<PointLightComponent>(defaultPointLight);
                }
                break;
            case ComponentKind::directionalLight:
                writer.add<DirectionalLightComponent>(starterLight);
                break;
        }
    });
    if (added) {
        emit componentsChanged();
    }
    return added;
}

Transform SceneSession::nextTransform() const {
    std::set<f32> occupied;
    for (const auto& entity : m_scene.entitiesWith<Transform>()) {
        occupied.insert(entity.get<Transform>().entityToWorld[3].x);
    }
    f32 x = markerSpacing / 2.0f;
    while (occupied.contains(x)) {
        x += markerSpacing;
    }
    return transformAt(x);
}

}  // namespace sl::editor
