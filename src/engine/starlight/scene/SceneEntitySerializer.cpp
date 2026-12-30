#include "SceneEntitySerializer.hh"

#include <algorithm>
#include <iterator>
#include <string>
#include <typeindex>
#include <utility>
#include <variant>
#include <vector>

#include "Scene.hh"
#include "SceneResourceLoader.hh"
#include "files/SceneField.hh"

namespace sl::details {
namespace {

struct PendingModel {
    Entity entity;
    Str key;
};

// Resolve references only after validating every entity and the resource graph.
struct EntityRestoreContext {
    const SceneResourceDescriptions& descriptions;
    std::vector<PendingModel> pendingModels;
    i64 version;
};

struct ComponentRule {
    Str key;
    std::type_index type;
    Result<void> (*read)(const SceneField&, Entity, EntityRestoreContext&);
    Result<SceneValue> (*write)(EntityView, const SceneResources&);

    template <class T, auto readValue, auto writeValue>
    static ComponentRule make(Str key);
};

template <class T, auto readValue, auto writeValue>
ComponentRule ComponentRule::make(Str key) {
    return {
        .key = std::move(key),
        .type = typeid(T),
        .read = [](const SceneField& field, Entity entity,
                   EntityRestoreContext& context) -> Result<void> {
            Result<T> value = readValue(field, context.version);
            if (not value) {
                return Error::unexpected(value.error());
            }
            return entity.add<T>(std::move(*value));
        },
        .write = [](
                     EntityView entity, const SceneResources&
                 ) -> Result<SceneValue> { return writeValue(entity.get<T>()); }
    };
}

const ComponentRule rules[] = {
    ComponentRule::make<
        Name, [](const SceneField& field, i64) { return Name{field.text()}; },
        [](const Name& name) { return name.get(); }>("name"),
    ComponentRule::make<
        Tag<Str>,
        [](const SceneField& field, i64) { return Tag<Str>{field.text()}; },
        [](const Tag<Str>& tag) { return tag.get(); }>("tag"),
    ComponentRule::make<
        Transform,
        [](const SceneField& field, i64 version) -> Result<Transform> {
            if (version == 1 || field.has("entityToWorld")) {
                field.rejectUnknownFields({"entityToWorld"});
                return Transform{field["entityToWorld"].matrix()};
            }
            field.rejectUnknownFields({"position", "rotationDegrees", "scale"});
            return Transform::fromValues(
                {.position = field["position"].vec3(),
                 .rotationDegrees = field["rotationDegrees"].vec3(),
                 .scale = field["scale"].vec3()}
            );
        },
        [](const Transform& transform) {
            if (const auto& values = transform.authoredValues()) {
                return SceneObject{
                    {"position", SceneField::encode(values->position)},
                    {"rotationDegrees",
                     SceneField::encode(values->rotationDegrees)},
                    {"scale", SceneField::encode(values->scale)}
                };
            }
            return SceneObject{
                {"entityToWorld", SceneField::encode(transform.entityToWorld())}
            };
        }>("transform"),
    ComponentRule::make<
        BoundingBoxComponent,
        [](const SceneField& field, i64) -> Result<BoundingBoxComponent> {
            const auto source = field["source"].text();
            if (source == "model") {
                field.rejectUnknownFields({"source"});
                return BoundingBoxComponent{};
            }
            if (source == "custom") {
                field.rejectUnknownFields({"source", "center", "halfExtents"});
                return BoundingBoxComponent{CustomBounds{
                    .center = field["center"].vec3(),
                    .halfExtents = field["halfExtents"].vec3()
                }};
            }
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Unknown bounding box source"
            );
        },
        [](const BoundingBoxComponent& component) {
            if (const auto* box =
                    std::get_if<CustomBounds>(&component.source)) {
                return SceneObject{
                    {"source", Str{"custom"}},
                    {"center", SceneField::encode(box->center)},
                    {"halfExtents", SceneField::encode(box->halfExtents)}
                };
            }
            return SceneObject{{"source", Str{"model"}}};
        }>("boundingBox"),
    ComponentRule::make<
        PointLightComponent,
        [](const SceneField& field, i64) {
            field.rejectUnknownFields(
                {"color", "intensity", "range", "castsShadows", "cone"}
            );
            auto light = PointLightComponent{
                .color = field["color"].vec3(),
                .intensity = field["intensity"].number(),
                .range = field["range"].number(),
                .castsShadows = field["castsShadows"].boolean()
            };

            if (field.has("cone")) {
                const auto cone = field["cone"];
                cone.rejectUnknownFields(
                    {"directionFrom", "innerAngleDegrees", "outerAngleDegrees"}
                );

                light.cone = SpotCone{
                    .directionFrom = cone["directionFrom"].vec3(),
                    .innerAngleDegrees = cone["innerAngleDegrees"].number(),
                    .outerAngleDegrees = cone["outerAngleDegrees"].number(),
                };
                if (const auto cosines = light.cone->cosines(); not cosines) {
                    cone.fail(cosines.error().message());
                }
            }
            return light;
        },
        [](const PointLightComponent& light) {
            SceneObject result{
                {"color", SceneField::encode(light.color)},
                {"intensity", light.intensity},
                {"range", light.range},
                {"castsShadows", light.castsShadows}
            };

            if (light.cone) {
                const auto& cone = *light.cone;
                SceneObject coneFields{
                    {"directionFrom", SceneField::encode(cone.directionFrom)},
                    {"innerAngleDegrees", cone.innerAngleDegrees},
                    {"outerAngleDegrees", cone.outerAngleDegrees},
                };
                result.emplace("cone", std::move(coneFields));
            }
            return result;
        }>("pointLight"),
    ComponentRule::make<
        RectLightComponent,
        [](const SceneField& field, i64) {
            field.rejectUnknownFields(
                {"halfWidth", "halfHeight", "radiance", "range"}
            );
            return RectLightComponent{
                .halfWidth = field["halfWidth"].vec3(),
                .halfHeight = field["halfHeight"].vec3(),
                .radiance = field["radiance"].vec3(),
                .range = field["range"].number(),
            };
        },
        [](const RectLightComponent& light) {
            return SceneObject{
                {"halfWidth", SceneField::encode(light.halfWidth)},
                {"halfHeight", SceneField::encode(light.halfHeight)},
                {"radiance", SceneField::encode(light.radiance)},
                {"range", light.range},
            };
        }>("rectLight"),
    ComponentRule::make<
        DirectionalLightComponent,
        [](const SceneField& field,
           i64 version) -> Result<DirectionalLightComponent> {
            const DirectionalLight light{
                .directionTo = field["directionTo"].vec3(),
                .intensity = field["intensity"].number(),
                .color =
                    field.has("color") ? field["color"].vec3() : Vec3f{1.0f},
            };
            if (version == 1) {
                field.rejectUnknownFields(
                    {"directionTo", "intensity", "color"}
                );
                return DirectionalLightComponent{light};
            }
            field.rejectUnknownFields(
                {"directionTo", "intensity", "color", "azimuthDegrees",
                 "elevationDegrees"}
            );
            const auto values = DirectionalLightValues::fromLightAndAngles(
                light, field["azimuthDegrees"].number(),
                field["elevationDegrees"].number()
            );
            if (not values) {
                return Error::unexpected(values.error());
            }
            return DirectionalLightComponent{*values};
        },
        [](const DirectionalLightComponent& component) {
            const auto light = component.light();
            SceneObject result{
                {"directionTo", SceneField::encode(light->directionTo)},
                {"intensity", light->intensity},
                {"azimuthDegrees", component.values().azimuthDegrees()},
                {"elevationDegrees", component.values().elevationDegrees()}
            };
            if (light->color != Vec3f{1.0f}) {
                result.emplace("color", SceneField::encode(light->color));
            }
            return result;
        }>("directionalLight"),
    {.key = "model",
     .type = typeid(ModelComponent),
     .read = [](const SceneField& field, Entity entity,
                EntityRestoreContext& context) -> Result<void> {
         auto key = field.text();
         const auto it = context.descriptions.find(key);
         if (it == context.descriptions.end() ||
             SceneResources::isSkybox(it->second)) {
             return Error::unexpected(
                 kc::ErrorCode::invalidArgument, "Unknown model '{}'", key
             );
         }
         context.pendingModels.push_back(
             {.entity = entity, .key = std::move(key)}
         );
         return {};
     },
     .write = [](EntityView entity,
                 const SceneResources& resources) -> Result<SceneValue> {
         return resources.keyFor(entity.get<ModelComponent>().model);
     }}
};

}  // namespace

Result<void> SceneEntitySerializer::restore(
    Scene& scene, const SceneResourceLoader* loader,
    SceneResourceDescriptions resources, const SceneArray& entities, i64 version
) {
    EntityRestoreContext context{
        .descriptions = resources, .pendingModels = {}, .version = version
    };
    for (size_t i = 0; i < entities.size(); ++i) {
        Result<void> status;
        const SceneField item{
            entities[i], status, "entities." + std::to_string(i)
        };
        item.rejectUnknownFields({"components"});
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
            if (auto r = rule->read(field, *entity, context); not r) {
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

    if (resources.empty()) {
        return {};
    }
    if (not loader) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene resources require an asset system"
        );
    }
    auto batch = loader->load(std::move(resources), scene.resources());
    if (not batch) {
        return Error::unexpected(batch.error());
    }
    if (auto r = scene.addResources(std::move(*batch)); not r) {
        return r;
    }

    for (const auto& binding : context.pendingModels) {
        const auto model = scene.resources().model(binding.key);
        if (not model) {
            return Error::unexpected(model.error());
        }
        if (auto r = binding.entity.add<ModelComponent>(*model); not r) {
            return r;
        }
    }
    return {};
}

Result<SceneArray> SceneEntitySerializer::capture(const Scene& scene) {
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
