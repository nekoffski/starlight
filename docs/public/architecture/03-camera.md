# 3. Camera and coordinate spaces

A camera supplies two matrices for one view. The camera pose and input
controller live on the engine thread. The render view owns the matrices it
captures, so later camera motion applies to a later request.

## 3.1 From model coordinates to clip coordinates

The request builder composes `modelToWorld` from the instance and its model's
node hierarchy. The camera's `worldToView` moves world coordinates into camera
space, and `viewToClip` projects them.
The stock shaders multiply column vectors by column-major matrices.

<figure>
  <img src="../figures/coordinate-spaces.svg" alt="Coordinate dataflow. A model-space vertex traverses modelToWorld, worldToView, and viewToClip to reach clip space. The draw supplies the first matrix and the view supplies the last two.">
  <figcaption><strong>Figure 3.1</strong> Position transforms for one draw. The normal uses a separate inverse-transpose transform before lighting in world space.</figcaption>
</figure>

`EulerCamera` starts looking along −Z with +Y up. It composes
`viewToWorld = T * Ry * Rx * Rz` with angles in radians, then inverts that
matrix. Its right-handed perspective projects the near and far planes to
depth 0 and 1 after the perspective divide.

[Camera math](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/camera/EulerCamera.cpp) ·
[Vertex shader](https://github.com/nekoffski/starlight/blob/main/assets/shaders/textured.slangh)

## 3.2 Pose and input policy

Fly and orbit controllers both update an Euler pose from window queries.
Fly uses camera-relative horizontal controls and a world-Y vertical control.
It resets its mouse sample across a focus, window, or drag change. Orbit derives an angle and radius around a center
and aims the camera at it. Pose and projection validation preserve the last
valid values on error. For application draws, aspect comes from the current
drawable in pixels.

[Fly controller](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/camera/FlyCameraController.cpp) ·
[Orbit controller](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/camera/OrbitCameraController.cpp) ·
[Coordinate and controller tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/camera/Camera.test.cpp)
