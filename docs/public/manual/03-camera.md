# 3. Camera

A camera supplies two matrices for a view. `worldToView` moves world coordinates
into camera space. `viewToClip` projects camera-space coordinates for rendering.

## 3.1 Set pose and projection

`EulerCamera` starts at the origin looking along negative Z, with positive Y
up. Set position and yaw, pitch, and roll through `setPose()`. Angles are in
radians. The default perspective uses a 60-degree vertical field of view,
a near plane of 0.1, and a far plane of 1000.

```cpp
sl::EulerCamera camera;
auto pose = camera.pose();
pose.position = sl::Vec3f{0.0f, 1.0f, 5.0f};
const auto r = camera.setPose(pose);
```

Check the result of a pose or projection change. Non-finite values and invalid
projection ranges leave the previous state in place. The near plane must be
positive and smaller than the far plane. The field of view must be between
zero and pi.
[EulerCamera](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/camera/EulerCamera.cpp)

## 3.2 Choose a controller

| Controller | Keys and behavior |
| --- | --- |
| Fly | **WASD** moves along camera axes, **Q/E** along world Y. Hold the right mouse button to look and use **Z/C** to roll. |
| Orbit | **WASD** changes angle, **Q/E** changes distance. Start with the camera away from the orbit center. |

Both controllers take elapsed time in seconds and read the window's current
input. Fly mouse rotation uses pixel displacement. The orbit controller limits
distance to 0.25–100 units and elevation to ±89 degrees.
[Fly controls](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/camera/FlyCameraController.cpp) ·
[Orbit controls](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/camera/OrbitCameraController.cpp)

## 3.3 Submit a view

Pass the camera to `Application::draw()` for a single window. The application
uses the drawable's pixel aspect ratio and skips a zero-sized drawable. If you
assemble the request yourself, pass the aspect for each view to `matrices()`.
The request owns its matrix values, so later camera movement affects the
next request.
[Camera interface](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/camera/Camera.hh)
