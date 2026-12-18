#include "SceneComponentPersistence.hh"

#include <algorithm>

#include "files/SceneField.hh"

namespace sl::details {
namespace {

struct PendingModel {
    Entity entity;
    Str key;
};

// Resolve references only after validating every entity and the resource graph.
struct ResourceBindings {
    const SceneResourceDescriptions& descriptions;
    std::vector<PendingModel> models;
};

struct ComponentRule {
    Str key;
    std::type_index type;
    Result<void> (*read)(const SceneField&, Entity, ResourceBindings&);
    Result<SceneValue> (*write)(EntityView, const SceneResources&);
};

template <class T, auto read, auto write>
ComponentRule component(Str key) {
    return {
        std::move(key), typeid(T),
        [](const SceneField& field, Entity entity, ResourceBindings&) {
            return entity.add<T>(read(field));
        },
        [](EntityView entity, const SceneResources&) -> Result<SceneValue> {
            return write(entity.get<T>());
        }
    };
}

const ComponentRule rules[] = {
    component<
        Name, [](const SceneField& field) { return Name{field.text()}; },
        [](const Name& name) { return name.get(); }>("name"),
    component<
        Tag<Str>,
        [](const SceneField& field) { return Tag<Str>{field.text()}; },
        [](const Tag<Str>& tag) { return tag.get(); }>("tag"),
    component<
        Transform,
        [](const SceneField& field) {
            field.only({"entityToWorld"});
            return Transform{field["entityToWorld"].matrix()};
        },
        [](const Transform& transform) {
            return SceneObject{
                {"entityToWorld", SceneField::encode(transform.entityToWorld)}
            };
        }>("transform"),
    component<
        PointLightComponent,
        [](const SceneField& field) {
            field.only({"color", "intensity", "range", "castsShadows"});
            return PointLightComponent{
                .color = field["color"].vec3(),
                .intensity = field["intensity"].number(),
                .range = field["range"].number(),
                .castsShadows = field["castsShadows"].boolean()
            };
        },
        [](const PointLightComponent& light) {
            return SceneObject{
                {"color", SceneField::encode(light.color)},
                {"intensity", light.intensity},
                {"range", light.range},
                {"castsShadows", light.castsShadows}
            };
        }>("pointLight"),
    component<
        DirectionalLightComponent,
        [](const SceneField& field) {
            field.only({"directionTo", "intensity"});
            return DirectionalLight{
                .directionTo = field["directionTo"].vec3(),
                .intensity = field["intensity"].number()
            };
        },
        [](const DirectionalLightComponent& component) {
            const auto light = component.light();
            return SceneObject{
                {"directionTo", SceneField::encode(light->directionTo)},
                {"intensity", light->intensity}
            };
        }>("directionalLight"),
    {"model", typeid(ModelComponent),
     [](const SceneField& field, Entity entity,
        ResourceBindings& pending) -> Result<void> {
         auto key = field.text();
         const auto it = pending.descriptions.find(key);
         if (it == pending.descriptions.end() ||
             std::holds_alternative<PanoramaResource>(it->second)) {
             return Error::unexpected(
                 kc::ErrorCode::invalidArgument, "Unknown model '{}'", key
             );
         }
         pending.models.push_back({entity, std::move(key)});
         return {};
     },
     [](EntityView entity,
        const SceneResources& resources) -> Result<SceneValue> {
         return resources.keyFor(entity.get<ModelComponent>().model);
     }}
};
}  // namespace

Result<void> SceneComponentPersistence::restoreEntities(
    Scene& scene, const SceneResourceLoader& loader,
    SceneResourceDescriptions resources, const SceneArray& entities
) {
    ResourceBindings pending{resources, {}};
    for (size_t i = 0; i < entities.size(); ++i) {
        Result<void> status;
        const SceneField item{
            entities[i], status, "entities." + std::to_string(i)
        };
        item.only({"components"});
        const auto components = item["components"];
        const auto entity = scene.createEntity();
        if (not entity) {
            return Error::unexpected(entity.error());
        }
        for (const auto& [key, value] : components.object()) {
            const auto field = components.child(value, key);
            const auto rule =
                std::ranges::find(rules, key, &ComponentRule::key);
            if (rule == std::end(rules)) {
                field.fail("Unknown component");
                return status;
            }
            if (auto r = rule->read(field, *entity, pending); not r) {
                field.fail(r.error().message());
            }
            if (not status) {
                return status;
            }
        }
        if (not status) {
            return status;
        }
    }
    auto batch = loader.load(std::move(resources), scene.resources());
    if (not batch) {
        return Error::unexpected(batch.error());
    }
    if (auto r = scene.addResources(std::move(*batch)); not r) {
        return r;
    }
    for (const auto& binding : pending.models) {
        auto model = scene.resources().model(binding.key);
        if (not model) {
            return Error::unexpected(model.error());
        }
        if (auto r = binding.entity.add<ModelComponent>(*model); not r) {
            return r;
        }
    }
    return {};
}

Result<SceneArray> SceneComponentPersistence::captureEntities(
    const Scene& scene
) {
    SceneArray entities;
    for (const auto& entity : scene.entitiesWith<>()) {
        SceneObject components;
        const auto types = entity.componentTypes();
        if (not types) {
            return Error::unexpected(types.error());
        }
        for (auto type : *types) {
            const auto rule =
                std::ranges::find(rules, type, &ComponentRule::type);
            if (rule == std::end(rules)) {
                return Error::unexpected(
                    kc::ErrorCode::invalidArgument,
                    "Entity {} has unsupported component '{}'", entities.size(),
                    type.name()
                );
            }
            auto value = rule->write(entity, scene.resources());
            if (not value) {
                return Error::unexpected(
                    value.error().code(), "Entity {}.{}: {}", entities.size(),
                    rule->key, value.error().message()
                );
            }
            components.emplace(rule->key, std::move(*value));
        }
        entities.emplace_back(
            SceneObject{{"components", std::move(components)}}
        );
    }
    return entities;
}

}  // namespace sl::details
