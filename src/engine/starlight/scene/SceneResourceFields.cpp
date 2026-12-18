#include "SceneResourceFields.hh"

#include <algorithm>
#include <array>
#include <concepts>
#include <string_view>
#include <type_traits>

#include "starlight/core/Core.hh"

namespace sl::details {
namespace {

struct PrimitiveKind {
    PrimitiveShape shape;
    std::string_view kind;
};

constexpr std::array primitiveKinds{
    PrimitiveKind{PrimitiveShape::cube, "cube"},
    PrimitiveKind{PrimitiveShape::sphere, "sphere"},
};

}  // namespace

SceneResourceDescriptions SceneResourceFields::read(const SceneField& field) {
    SceneResourceDescriptions result;
    for (const auto& [key, value] : field.object()) {
        const auto item = field.child(value, key);
        const auto kind = item["kind"].text();
        if (kind == "gltf" || kind == "panorama") {
            item.only({"kind", "path", "shader"});
            const auto path = item["path"].text();
            const auto shader = item["shader"].text();
            if (kind == "gltf") {
                result.emplace(key, GltfResource{path, shader});
            } else {
                result.emplace(key, PanoramaResource{path, shader});
            }
        } else if (kind == "modelAsset") {
            item.only({"kind", "guid", "shader"});
            auto guid = AssetGuid::parse(item["guid"].text());
            if (not guid) {
                item["guid"].fail(guid.error().message());
            } else {
                result.emplace(
                    key, ModelAssetResource{*guid, item["shader"].text()}
                );
            }
        } else if (
            const auto primitive =
                std::ranges::find(primitiveKinds, kind, &PrimitiveKind::kind);
            primitive != primitiveKinds.end()
        ) {
            item.only(
                {"kind", "name", "shader", "baseColor", "perceptualRoughness",
                 "metallic", "emissiveRadiance"}
            );
            result.emplace(
                key,
                PrimitiveResource{
                    .shape = primitive->shape,
                    .name = item["name"].text(),
                    .shader = item["shader"].text(),
                    .baseColor = item["baseColor"].vec4(),
                    .perceptualRoughness = item["perceptualRoughness"].number(),
                    .metallic = item["metallic"].number(),
                    .emissiveRadiance = item["emissiveRadiance"].vec3()
                }
            );
        } else if (kind == "attachment") {
            item.only(
                {"kind", "base", "parent", "mesh", "name", "localToParent"}
            );
            result.emplace(
                key, AttachmentResource{
                         .base = item["base"].text(),
                         .parent = item["parent"].text(),
                         .mesh = item["mesh"].text(),
                         .name = item["name"].text(),
                         .localToParent = item["localToParent"].matrix()
                     }
            );
        } else {
            item.fail("Unknown resource kind " + kind);
        }
    }
    return result;
}

SceneObject SceneResourceFields::write(
    const SceneResourceDescriptions& descriptions
) {
    SceneObject result;
    for (const auto& [key, value] : descriptions) {
        result.emplace(
            key,
            std::visit(
                [](const auto& item) -> SceneObject {
                    using T = std::remove_cvref_t<decltype(item)>;
                    if constexpr (std::same_as<T, PrimitiveResource>) {
                        const auto primitive = std::ranges::find(
                            primitiveKinds, item.shape, &PrimitiveKind::shape
                        );
                        log::expect(
                            primitive != primitiveKinds.end(),
                            "Missing primitive resource kind"
                        );
                        return {
                            {"kind", Str{primitive->kind}},
                            {"name", item.name},
                            {"shader", item.shader},
                            {"baseColor", SceneField::encode(item.baseColor)},
                            {"perceptualRoughness", item.perceptualRoughness},
                            {"metallic", item.metallic},
                            {"emissiveRadiance",
                             SceneField::encode(item.emissiveRadiance)}
                        };
                    } else if constexpr (std::same_as<T, AttachmentResource>) {
                        return {
                            {"kind", "attachment"},
                            {"name", item.name},
                            {"base", item.base},
                            {"parent", item.parent},
                            {"mesh", item.mesh},
                            {"localToParent",
                             SceneField::encode(item.localToParent)}
                        };
                    } else if constexpr (std::same_as<T, ModelAssetResource>) {
                        return {
                            {"kind", "modelAsset"},
                            {"guid", item.guid.text()},
                            {"shader", item.shader}
                        };
                    } else if constexpr (std::same_as<T, GltfResource>) {
                        return {
                            {"kind", "gltf"},
                            {"path", item.path},
                            {"shader", item.shader}
                        };
                    } else if constexpr (std::same_as<T, PanoramaResource>) {
                        return {
                            {"kind", "panorama"},
                            {"path", item.path},
                            {"shader", item.shader}
                        };
                    } else {
                        static_assert(false, "Missing scene resource writer");
                    }
                },
                value
            )
        );
    }
    return result;
}

}  // namespace sl::details
