#include "LanternControls.hh"

#include "starlight/scene/Scene.hh"

namespace sl::sandbox {
namespace {

constexpr PointLightComponent lanternLight{
    .color = {1.0f, 0.40f, 0.12f},
    .intensity = 4.5f,
    .range = 3.4f,
    .castsShadows = false,
};

}  // namespace

Result<LanternControls> LanternControls::create(Scene& scene, WindowId window) {
    Opt<Entity> target;
    for (const auto& entity : scene.entitiesWith<Tag<Str>>()) {
        if (entity.get<Tag<Str>>().get() != "lantern") {
            continue;
        }
        if (target || not entity.read<Name>() || not entity.read<Transform>()) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument,
                "Expected a unique lantern tag with name and transform"
            );
        }
        target = entity;
    }
    return LanternControls{target.value_or(Entity{}), window};
}
Result<void> LanternControls::handle(const KeyPressedEvent& event) const {
    const auto key = event.key;
    const bool lanternKey =
        key == Key::space || key == Key::l || key == Key::backspace;
    if (event.window != m_window || event.repeat || not lanternKey) {
        return {};
    }

    const auto light = m_lantern.find<PointLightComponent>();
    if (not light) {
        log::info("Lantern selection has expired");
        return {};
    }

    if (key == Key::space) {
        const auto transform = m_lantern.get<Transform>();
        auto position = Vec3f(transform.entityToWorld()[3]);
        position.x = -position.x;
        const auto moved = transform.withPosition(position);
        if (not moved) {
            return Error::unexpected(moved.error());
        }
        const auto r = m_lantern.set(*moved);
        if (r) {
            log::info("Lantern moved to x={:.2f}", position.x);
        }
        return r;
    }
    if (key == Key::l) {
        const bool attached = *light != nullptr;
        const auto r = m_lantern.transaction([attached](EntityWriter& writer) {
            if (attached) {
                writer.remove<PointLightComponent>();
            } else {
                writer.add<PointLightComponent>(lanternLight);
            }
            writer.set(Name{attached ? "Marker" : "Lantern"});
        });
        if (r) {
            log::info(
                "{} point light. Selection is {}",
                attached ? "Detached" : "Attached", m_lantern.get<Name>().get()
            );
        }
        return r;
    }

    const auto r = m_lantern.destroy();
    if (r) {
        log::info("Lantern entity deleted");
    }
    return r;
}

}  // namespace sl::sandbox
