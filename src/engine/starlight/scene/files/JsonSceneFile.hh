#pragma once

#include <kcore/Concepts.hh>

#include "SceneValue.hh"
#include "starlight/core/Error.hh"

namespace sl::details {

class JsonSceneFile : public kc::StaticClass {
   public:
    static Result<SceneValue> decode(const Str& bytes);
    static Result<Str> encode(const SceneValue& value);
};

}  // namespace sl::details
