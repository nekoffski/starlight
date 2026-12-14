#pragma once

#include <map>
#include <variant>
#include <vector>

#include "starlight/core/Error.hh"

namespace sl::details {

// Objects and arrays contain SceneValue recursively. A struct lets us
// forward-declare the element type before defining the variant. A type
// alias would require the complete list of alternatives up front.
struct SceneValue;

using SceneObject = std::map<Str, SceneValue>;
using SceneArray = std::vector<SceneValue>;

struct SceneValue : std::variant<bool, i64, f64, Str, SceneArray, SceneObject> {
    using variant::variant;
};

}  // namespace sl::details
