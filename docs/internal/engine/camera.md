# Camera

## Pose and projection

Euler pose is right-handed with +Y up, angles in radians, and zero rotation
looking along -Z. It inverts `T * Ry * Rx * Rz` for `worldToView` and uses
`perspectiveRH_ZO` for 0..1 depth. Invalid pose or projection updates preserve
the last valid state. A view's aspect ratio comes from the drawable in pixels
when `Application::draw()` constructs the request.
[EulerCamera](../../../src/engine/starlight/camera/EulerCamera.cpp) ·
[Application](../../../src/engine/starlight/app/Application.cpp)

## Controllers

The fly controller moves the camera from held input, uses mouse deltas during
a drag, and resets its cursor sample on a focus or window change. The orbit
controller derives angles and radius from the current pose relative to its
center. It updates that pose to face the center. Both use the window interface
and keep input policy outside matrix calculation.
[Fly controller](../../../src/engine/starlight/camera/FlyCameraController.cpp) ·
[Orbit controller](../../../src/engine/starlight/camera/OrbitCameraController.cpp) ·
[Camera tests](../../../src/engine/tests/camera/Camera.test.cpp)
