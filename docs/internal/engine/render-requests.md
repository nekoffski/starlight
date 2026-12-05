# Render requests

## Scene capture

`RenderRequestBuilder::setScene()` collects model references with copied
instance transforms. It resolves point-light positions from transform
components, shares immutable directional lights, and captures the background
and irradiance. A later scene edit affects the next capture. At build time the
builder resolves the skybox's published handles and combines scene draws with
explicit draws. [Request builder](../../../src/engine/starlight/scene/RenderRequestBuilder.cpp)

## Draw assembly

For each model node the builder composes `parentToWorld * localToParent`.
Roots use the instance transform as their parent transform. A mesh-bearing
node gets a `transform` block with its model matrix and a normal matrix
derived from the inverse transpose of the linear transform. A non-finite
composition or an invalid normal transform fails before submission.
[Request builder](../../../src/engine/starlight/scene/RenderRequestBuilder.cpp) ·
[TransformParameters](../../../src/engine/starlight/renderer/core/TransformParameters.cpp)

Mesh parts become draw items using published primitive handles and material
bindings. The builder combines material and draw parameters and unions the
sampled dependencies into the request. Each view holds a surface, an optional
camera matrix snapshot, and named parameter blocks. The request owns its
payload but carries non-owning GPU handles. The builder or another caller owner
keeps the backing assets alive through acceptance.
[Request types](../../../src/engine/starlight/renderer/frontend/RenderRequest.hh) ·
[Draw assembly tests](../../../src/engine/tests/asset/AssetSystem.test.cpp)
