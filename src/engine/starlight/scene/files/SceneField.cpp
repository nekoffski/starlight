#include "SceneField.hh"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <variant>

namespace sl::details {

void SceneField::fail(const Str& reason) const {
    if (m_status) {
        m_status = Error::unexpected(
            kc::ErrorCode::invalidArgument, "{}: {}", m_path, reason
        );
    }
}

SceneField SceneField::child(const SceneValue& value, const Str& name) const {
    return {value, m_status, m_path + "." + name};
}

const SceneObject& SceneField::object() const {
    if (const auto* value = std::get_if<SceneObject>(&m_value)) {
        return *value;
    }
    fail("Expected an object");
    static const SceneObject empty;
    return empty;
}

void SceneField::rejectUnknownFields(
    std::initializer_list<std::string_view> names
) const {
    for (const auto& [key, value] : object()) {
        if (std::ranges::find(names, key) == names.end()) {
            child(value, key).fail("Unknown field");
        }
    }
}

bool SceneField::has(const Str& name) const { return object().contains(name); }

SceneField SceneField::operator[](const Str& name) const {
    const auto& values = object();
    const auto it = values.find(name);
    if (it != values.end()) {
        return child(it->second, name);
    }
    fail("Missing field " + name);
    static const SceneValue missing{false};
    return child(missing, name);
}

const SceneArray& SceneField::array(Opt<size_t> count) const {
    const auto* values = std::get_if<SceneArray>(&m_value);
    if (values && (not count || values->size() == *count)) {
        return *values;
    }
    fail(
        count ? "Expected array of length " + std::to_string(*count)
              : "Expected array"
    );
    static const SceneArray empty;
    return empty;
}

Str SceneField::text() const {
    if (const auto* value = std::get_if<Str>(&m_value)) {
        return *value;
    }
    fail("Expected string");
    return {};
}

bool SceneField::boolean() const {
    if (const auto* value = std::get_if<bool>(&m_value)) {
        return *value;
    }
    fail("Expected boolean");
    return false;
}

i64 SceneField::integer() const {
    if (const auto* value = std::get_if<i64>(&m_value)) {
        return *value;
    }
    fail("Expected integer");
    return 0;
}

f32 SceneField::number() const {
    if (const auto* value = std::get_if<i64>(&m_value)) {
        return static_cast<f32>(*value);
    }
    if (const auto* value = std::get_if<f64>(&m_value);
        value && std::abs(*value) <= std::numeric_limits<f32>::max()) {
        const auto narrowed = static_cast<f32>(*value);
        if (narrowed != 0 || *value == 0) {
            return narrowed;
        }
    }
    fail("Expected finite float in range");
    return 0;
}

Vec3f SceneField::vec3() const {
    Vec3f value{};
    int i = 0;
    for (const auto& item : array(value.length())) {
        value[i] = child(item, std::to_string(i)).number();
        ++i;
    }
    return value;
}

Vec4f SceneField::vec4() const {
    Vec4f value{};
    int i = 0;
    for (const auto& item : array(value.length())) {
        value[i] = child(item, std::to_string(i)).number();
        ++i;
    }
    return value;
}

Mat4f SceneField::matrix() const {
    Mat4f value{1.0f};
    int i = 0;
    for (const auto& item : array(value.length())) {
        value[i] = child(item, std::to_string(i)).vec4();
        ++i;
    }
    return value;
}

SceneValue SceneField::encode(const Vec3f& v) {
    return SceneArray{v.x, v.y, v.z};
}
SceneValue SceneField::encode(const Vec4f& v) {
    return SceneArray{v.x, v.y, v.z, v.w};
}
SceneValue SceneField::encode(const Mat4f& m) {
    return SceneArray{
        SceneField::encode(m[0]), SceneField::encode(m[1]),
        SceneField::encode(m[2]), SceneField::encode(m[3])
    };
}

}  // namespace sl::details
