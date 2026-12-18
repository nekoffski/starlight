#pragma once

#include <array>
#include <string_view>
#include <variant>

#include "starlight/asset/AssetGuid.hh"
#include "starlight/geometry/PrimitiveShape.hh"

namespace sl::editor {

using ModelSource = std::variant<PrimitiveShape, AssetGuid>;

struct BuiltinModel {
    PrimitiveShape shape;
    std::string_view label;
    // Keep saved node names and resource keys stable when labels change.
    std::string_view nodeName;
    std::string_view resourceKey;
};

inline constexpr std::array builtinModels{
    BuiltinModel{PrimitiveShape::cube, "Cube", "Cube", "builtin/cube"},
    BuiltinModel{PrimitiveShape::sphere, "Sphere", "Sphere", "builtin/sphere"},
};

}  // namespace sl::editor
