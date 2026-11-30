#include "MaterialDemo.hh"

#include <cmath>
#include <kcore/Unwrap.hh>

namespace sl::sandbox {
namespace {

constexpr Vec3f orbitCenter{0.0f, 1.1f, 0.0f};

}  // namespace

MaterialDemo::MaterialDemo(Application& app, WindowId)
    : m_materialScene(app.assets(), MaterialScene::PointShadows::disabled),
      m_cameraController(orbitCenter) {
    const Vec3f cameraOffset{0.0f, 2.0f, 8.8f};
    kc::unwrap(m_camera.setPose(
        {.position = orbitCenter + cameraOffset,
         .pitchRadians = -std::atan2(cameraOffset.y, cameraOffset.z)}
    ));
    kc::unwrap(
        m_camera.setProjection({.verticalFovRadians = glm::radians(42.0f)})
    );
}

Result<void> MaterialDemo::update(const Window& window, f32 deltaTime) {
    return m_cameraController.update(m_camera, window, deltaTime);
}

Result<DrawOutcome> MaterialDemo::draw(
    Application& app, const RenderWindow& window
) const {
    return app.draw(
        window, m_materialScene.scene(), m_camera, m_materialScene.drawOptions()
    );
}

}  // namespace sl::sandbox
