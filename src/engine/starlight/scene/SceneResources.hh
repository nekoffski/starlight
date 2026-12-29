#pragma once

#include <map>
#include <variant>

#include "starlight/asset/AssetGuid.hh"
#include "starlight/asset/Geometry.hh"
#include "starlight/asset/Model.hh"
#include "starlight/asset/Sampler.hh"
#include "starlight/asset/Shader.hh"
#include "starlight/asset/Texture.hh"
#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/geometry/PrimitiveShape.hh"
#include "starlight/math/Math.hh"
#include "starlight/renderer/frame/RenderScene.hh"
#include "starlight/renderer/lighting/DiffuseIrradiance.hh"
#include "starlight/renderer/sky/Background.hh"

namespace sl {

class SceneResourceBatch;
class SceneResourceLoader;

struct SpecularEnvironmentAssets {
    TextureRef texture;
    SamplerRef sampler;

    Result<SpecularEnvironment> snapshot() const;
};

struct Skybox {
    TextureRef texture;
    SamplerRef sampler;
    ShaderRef shader;
    GeometryRef fullscreenTriangle;

    Result<SkyboxBackground> snapshot() const;
    bool operator==(const Skybox&) const = default;
};

struct ModelAssetResource {
    AssetGuid guid;
    Str shader;
};

struct GltfResource {
    Str path;
    Str shader;
};

struct PrimitiveResource {
    PrimitiveShape shape{PrimitiveShape::cube};
    Str name;
    Str shader;
    Vec4f baseColor{1.0f};
    f32 perceptualRoughness{1.0f};
    f32 metallic{};
    Vec3f emissiveRadiance{};

    bool operator==(const PrimitiveResource&) const = default;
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

struct PanoramaAssetResource {
    AssetGuid guid;
    Str shader;
};

using SceneResource = std::variant<
    GltfResource, ModelAssetResource, PrimitiveResource, AttachmentResource,
    PanoramaResource, PanoramaAssetResource>;
using SceneResourceDescriptions = std::map<Str, SceneResource>;

// Retains the inputs and published assets together, including inactive
// resources.
class SceneResources {
   public:
    const SceneResourceDescriptions& descriptions() const {
        return m_descriptions;
    }

    static bool isSkybox(const SceneResource& resource);
    Str availableKey(const Str& prefix) const;

    Result<ModelRef> model(const Str& key) const;
    Opt<ModelRef> findModel(const AssetGuid& guid) const;
    Result<Skybox> skybox(const Str& key) const;
    Opt<Str> findPanoramaKey(const AssetGuid& guid) const;

    Result<Str> keyFor(const ModelRef& model) const;
    Result<Str> keyFor(const Skybox& skybox) const;

   private:
    friend class Scene;
    friend class SceneResourceLoader;

    Result<void> validateAdditions(
        const SceneResourceDescriptions& descriptions
    ) const;
    Result<void> add(SceneResourceBatch&& batch);
    bool removeUnreferencedModel(const Str& key);

    struct LoadedEnvironment {
        Skybox skybox;
        DiffuseIrradiance irradiance;
        VertexLayout triangleLayout;

        Result<void> validate() const;
    };
    using LoadedSkybox = std::variant<Skybox, LoadedEnvironment>;
    Result<const LoadedEnvironment*> environment(const Str& key) const;
    static Result<const LoadedEnvironment*> preparedEnvironment(
        const SceneResourceBatch& batch, const Str& key
    );
    Opt<Str> projectPanoramaKeyFor(const Skybox& skybox) const;
    void removePanorama(const Str& key);
    static const Skybox& skybox(const LoadedSkybox& value);

    SceneResourceDescriptions m_descriptions;
    std::map<Str, ModelRef> m_models;
    std::map<Str, LoadedSkybox> m_skyboxes;
};

// A prepared addition. External attachment dependencies retain the models
// used during loading so publication can verify the destination scene.
class SceneResourceBatch {
   public:
    SceneResourceBatch(SceneResourceBatch&&) = default;
    SceneResourceBatch& operator=(SceneResourceBatch&&) = default;

    Result<ModelRef> model(const Str& key) const {
        return m_resources.model(key);
    }

   private:
    friend class SceneResources;
    friend class SceneResourceLoader;

    SceneResourceBatch() = default;

    SceneResources m_resources;
    std::map<Str, ModelRef> m_dependencies;
};

}  // namespace sl
