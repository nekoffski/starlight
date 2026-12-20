#pragma once

#include <initializer_list>
#include <string_view>
#include <utility>

#include "SceneValue.hh"
#include "starlight/core/Error.hh"
#include "starlight/math/Math.hh"

namespace sl::details {

// A cursor borrows the document and records the first field error. Check
// status before publishing a value constructed from a group of reads.
class SceneField {
   public:
    SceneField(const SceneValue& value, Result<void>& status, Str path)
        : m_value(value), m_status(status), m_path(std::move(path)) {}

    void fail(const Str& reason) const;
    void rejectUnknownFields(
        std::initializer_list<std::string_view> names
    ) const;

    bool has(const Str& name) const;
    SceneField operator[](const Str& name) const;
    SceneField child(const SceneValue& value, const Str& name) const;

    const SceneObject& object() const;
    const SceneArray& array(Opt<size_t> count = {}) const;

    Str text() const;
    bool boolean() const;
    i64 integer() const;
    f32 number() const;

    Vec3f vec3() const;
    Vec4f vec4() const;
    Mat4f matrix() const;

    static SceneValue encode(const Vec3f& value);
    static SceneValue encode(const Vec4f& value);
    static SceneValue encode(const Mat4f& value);

   private:
    const SceneValue& m_value;
    Result<void>& m_status;
    Str m_path;
};

}  // namespace sl::details
