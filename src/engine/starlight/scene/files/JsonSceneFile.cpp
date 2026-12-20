#include "JsonSceneFile.hh"

#include <concepts>
#include <kcore/serialization/Json.hh>
#include <limits>
#include <set>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace sl::details {
namespace {

Result<SceneValue> fromJson(
    const kc::Json& json, const kc::Json::json_pointer& path
) {
    if (json.is_object()) {
        SceneObject object;
        for (const auto& [key, child] : json.items()) {
            auto value = fromJson(child, path / key);
            if (not value) {
                return Error::unexpected(value.error());
            }
            object.emplace(key, std::move(*value));
        }
        return object;
    }
    if (json.is_array()) {
        SceneArray array;
        for (size_t i = 0; i < json.size(); ++i) {
            auto value = fromJson(json[i], path / i);
            if (not value) {
                return Error::unexpected(value.error());
            }
            array.push_back(std::move(*value));
        }
        return array;
    }
    if (json.is_boolean()) {
        return json.get<bool>();
    }
    if (json.is_string()) {
        return json.get<Str>();
    }
    if (json.is_number_unsigned() &&
        json.get<u64>() > static_cast<u64>(std::numeric_limits<i64>::max())) {
        return json.get<f64>();
    }
    if (json.is_number_integer()) {
        return json.get<i64>();
    }
    if (json.is_number_float()) {
        return json.get<f64>();
    }
    return Error::unexpected(
        kc::ErrorCode::invalidArgument, "Null scene value at scene{}",
        path.to_string()
    );
}

kc::Json toJson(const SceneValue& value) {
    return std::visit(
        [](const auto& item) -> kc::Json {
            using T = std::remove_cvref_t<decltype(item)>;
            if constexpr (std::same_as<T, SceneObject>) {
                auto result = kc::Json::object();
                for (const auto& [key, child] : item) {
                    result[key] = toJson(child);
                }
                return result;
            } else if constexpr (std::same_as<T, SceneArray>) {
                auto result = kc::Json::array();
                for (const auto& child : item) {
                    result.push_back(toJson(child));
                }
                return result;
            } else {
                return item;
            }
        },
        value
    );
}

}  // namespace

Result<SceneValue> JsonSceneFile::decode(const Str& bytes) {
    if (bytes.contains('\0')) {
        return Error::unexpected(
            kc::ErrorCode::jsonParsingError, "Unexpected NUL in scene JSON"
        );
    }

    using Event = kc::Json::parse_event_t;
    std::vector<std::set<Str>> keys;
    Opt<Str> duplicate;
    bool tooDeep = false;
    // The JSON DOM would otherwise keep only the last occurrence.
    const auto check = [&](int depth, Event event, kc::Json& value) {
        // Bound recursion when translating the DOM into scene values.
        constexpr int maxSceneDepth = 64;
        tooDeep |= depth > maxSceneDepth;
        if (event == Event::object_start) {
            keys.emplace_back();
        }
        if (event == Event::object_end) {
            keys.pop_back();
        }
        if (event == Event::key &&
            not keys.back().insert(value.get<Str>()).second) {
            duplicate = value.get<Str>();
        }
        return true;
    };

    try {
        const auto json = kc::Json::parse(bytes, check);
        if (tooDeep) {
            return Error::unexpected(
                kc::ErrorCode::jsonParsingError,
                "Excessive nesting in scene JSON"
            );
        }
        if (duplicate) {
            return Error::unexpected(
                kc::ErrorCode::jsonParsingError, "Duplicate JSON field '{}'",
                *duplicate
            );
        }
        return fromJson(json, kc::Json::json_pointer{});
    } catch (const kc::Json::exception& e) {
        return Error::unexpected(
            kc::ErrorCode::jsonParsingError, "Invalid scene JSON: {}", e.what()
        );
    }
}

Result<Str> JsonSceneFile::encode(const SceneValue& value) {
    try {
        return toJson(value).dump(2) + "\n";
    } catch (const kc::Json::exception& e) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Cannot encode scene JSON: {}",
            e.what()
        );
    }
}

}  // namespace sl::details
