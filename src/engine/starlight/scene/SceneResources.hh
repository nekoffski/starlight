#pragma once

#include <map>
#include <variant>
#include <vector>

#include "starlight/asset/AssetGuid.hh"
#include "starlight/asset/Model.hh"
#include "starlight/renderer/sky/Background.hh"

namespace sl {

class AssetSystem;

struct Skybox {
    TextureRef texture;
    SamplerRef sampler;
    ShaderRef shader;
    GeometryRef fullscreenTriangle;

    Result<SkyboxBackground> snapshot() const;
};

struct ModelAssetResource {
    AssetGuid guid;
    Str shader;
};

struct GltfResource {
    Str path;
    Str shader;
};

struct CubeResource {
    Str name;
    Str shader;
    Vec4f baseColor{1.0f};
    f32 perceptualRoughness{1.0f};
    f32 metallic{};
    Vec3f emissiveRadiance{};
};

struct AttachmentResource {
    Str base;
    Str parent;
    Str mesh;
    Str name;
    Mat4f localToParent{1.0f};
};

struct PanoramaResource {
    Str path;
    Str shader;
};

using SceneResource = std::variant<
    GltfResource, ModelAssetResource, CubeResource, AttachmentResource,
    PanoramaResource>;
using SceneResourceDescriptions = std::map<Str, SceneResource>;

// Retains the inputs and published assets together, including inactive
// resources.
class SceneResources {
   public:
    const SceneResourceDescriptions& descriptions() const {
        return m_descriptions;
    }
    Result<ModelRef> model(const Str& key) const;
    Result<Skybox> skybox(const Str& key) const;
    Result<Str> keyFor(const ModelRef& model) const;
    Result<Str> keyFor(const Skybox& skybox) const;

   private:
    struct CubeAssets;

    static bool validInputs(const SceneResource& resource);
    static Result<std::vector<Str>> buildOrder(
        const SceneResourceDescriptions& batch,
        const SceneResourceDescriptions& existing
    );
    static Result<CubeAssets> makeCubeAssets(AssetSystem& assets);
    Result<ModelRef> makeModel(
        AssetSystem& assets, const SceneResource& resource,
        Opt<CubeAssets>& cube, const AssetLookup& lookup
    ) const;
    static Result<Skybox> makePanorama(
        AssetSystem& assets, const PanoramaResource& source
    );

    friend class Scene;
    Result<void> add(
        AssetSystem& assets, SceneResourceDescriptions descriptions,
        const AssetLookup& lookup
    );
    SceneResourceDescriptions m_descriptions;
    std::map<Str, ModelRef> m_models;
    std::map<Str, Skybox> m_skyboxes;
};
}  // namespace sl
