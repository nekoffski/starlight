# Cameras and view parameters

[`Camera`](../src/engine/starlight/camera/Camera.hh) exposes
`matrices(aspectRatio)`, returning an owned
[`CameraMatrices`](../src/engine/starlight/math/CameraMatrices.hh) value containing
`worldToView` and `viewToClip`. Its `worldToClip()` helper multiplies projection
by view. Renderer messages carry matrix snapshots by value.
Camera implementations inherit the interface's noncopyable/nonmovable contract;
matrix snapshots remain copyable values.

## Euler pose and perspective

[`EulerCamera`](../src/engine/starlight/camera/EulerCamera.cpp) stores position,
yaw, pitch, and roll in radians, plus vertical field of view and near/far distances.
Its default pose is the origin with zero rotation. Perspective defaults to a
60-degree vertical field of view, near distance 0.1, and far distance 1000.

The camera uses right-handed world/view coordinates: +X right, +Y up, looking
along -Z at zero rotation. The camera-to-world transform is
`T(position) * Ry(yaw) * Rx(pitch) * Rz(roll)`; the view matrix applies its inverse.
Pitch is not clamped and roll is independent. This retains Euler-angle
singularities; the implementation constructs orientation directly instead of
using a world-up `lookAt` calculation.
A fixed up vector would constrain roll and become parallel to the forward vector
at vertical orientations. A rotated up vector could be used with `lookAt`, but
constructing it would require the camera orientation already calculated here.

Projection uses `glm::perspectiveRH_ZO` explicitly, mapping near/far depth to
0/1. The camera has no backend selector. Setters reject nonfinite values,
unrepresentable matrices, and invalid projection ranges (`0 < fov < pi`,
`0 < near < far`) without changing the previous state. `matrices()` rejects
nonfinite/nonpositive aspect ratios and nonfinite projection results. Matrices
are calculated on demand without mutable caches.
Pose and projection predicates are local camera helpers; matrix finiteness uses
the shared [`isFinite(Mat4f)`](../src/engine/starlight/math/Math.hh) utility.

The caller supplies the aspect ratio for each view.
[`Application::draw()`](../src/engine/starlight/app/Application.cpp) uses
[`Window::drawableSize()`](../src/engine/starlight/window/Window.hh), implemented
with SDL's pixel-size query, and skips zero-sized views. Camera code does not
subscribe to window events.

## Input controllers

[`FlyCameraController`](../src/engine/starlight/camera/FlyCameraController.cpp)
updates an `EulerCamera` from the `Window` interface and elapsed seconds:

- WASD moves along camera-local forward/right axes; Q/E moves along world Y.
- Combined movement is limited to 3 world units per second.
- Holding the right mouse button changes yaw/pitch, at 0.003 radians per pixel.
- Z/C changes roll, at 1.5 radians per second.

Mouse rotation uses pixel displacement independently of elapsed time. The
controller resets its previous cursor position when dragging stops, keyboard
focus is lost, or the source window changes. The first sample of a drag only
establishes its origin. Unfocused windows do not move the camera. Invalid update
durations return an invalid-argument error. Input policy is separate from camera
matrix calculation and from the renderer. Cursor capture and warping are not
implemented, so dragging remains limited by normal cursor movement.

[`OrbitCameraController`](../src/engine/starlight/camera/OrbitCameraController.cpp)
rotates an Euler camera around the center supplied to its constructor (the
origin by default). It derives spherical coordinates from the camera's current
position, so its starting distance and angle come from that pose. The camera
must start away from the center. Each focused update faces that center and sets
roll to zero, leaving projection settings unchanged.

- A/D orbits left/right and W/S orbits up/down at 1.5 radians per second per axis.
- Q moves out and E moves in at 3 world units per second.
- Distance is clamped to 0.25–100 units and elevation to ±89 degrees.

The orbit controller validates elapsed time and center coordinates, ignores
unfocused input, and reports invalid/zero distance or unrepresentable poses through
`Result`. It stores the center, without owning a camera or window. The sandbox
uses this controller by default around the scene origin. Wheel scaling and the
left-click object-rotation toggle remain separate
sandbox controls.

## Submission and shader layout

Each [`RenderView`](../src/engine/starlight/renderer/frontend/RenderRequest.hh)
owns a target, named parameter blocks, and optional `CameraMatrices`. The
sandbox supplies the typed matrices. The
[`ForwardRenderPath`](../src/engine/starlight/renderer/frontend/ForwardRenderPath.cpp)
checks both matrices for finite values and packs them into the stock `view`
block. Callers can also supply raw view blocks. The scene builder supplies the
model-to-world `transform` block per model draw. The shader computes
`projection * view * model * position` using column-major matrices and
`mul(matrix, vector)`.

The [shared vertex shader](../assets/shaders/textured.slangh) declares a 128-byte view block
(two float4x4 matrices) and a 64-byte transform block. Shader reflection
determines their bindings. Custom draws can supply a block named `view` through
a raw view. When typed matrices are present, the generated `view` block must
have a unique name within that pass's parameters.

[`RenderRequestBuilder`](../src/engine/starlight/scene/RenderRequestBuilder.cpp)
assembles the request. For each item and view, acceptance combines the item's
material/draw blocks with the view blocks named by that item's shader.
Unknown item blocks, missing required blocks, size mismatches and duplicate
names are errors. With no views, acceptance requires complete material/draw
blocks. This validation applies to raw and builder-produced requests.

The builder stores views by value and retains shared materials. The queued frame
owns the prepared view blocks even if the camera moves again.
[`DrawListEncoder`](../src/engine/starlight/renderer/frontend/DrawListEncoder.cpp)
uses the same view block selection as acceptance when binding parameters.
Declare resources that view bytes can select in the affected items' sampled
lists and in the frame resource list.

Every view renders the same scene items. The renderer's opaque pass selects depth behavior independently
of the camera matrices; views contain no depth switch. See
[Depth attachments and draw state](renderer-design.md#depth-attachments-and-draw-state).
Separate per-view visibility lists and UI passes are not implemented.

## Checks

[`Camera.test.cpp`](../src/engine/tests/camera/Camera.test.cpp) checks axes,
rotation order, perspective depth/aspect, rejected inputs, independent snapshots,
and controller movement/drag/focus behavior, plus orbit targeting, radius and
elevation limits, and rejected orbit inputs. Renderer
[builder tests](../src/engine/tests/asset/AssetSystem.test.cpp) check per-view
snapshots; renderer acceptance tests check parameter validation, and [recording tests](../src/engine/tests/renderer/Textures.test.cpp)
check independent view blocks after queueing. The
[Metal pixel test](../src/engine/tests/renderer/MetalTextures.test.cpp) binds both
view matrices and a separate object matrix and checks transformed coverage.
