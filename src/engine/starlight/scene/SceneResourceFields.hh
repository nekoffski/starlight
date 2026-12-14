#pragma once

#include <kcore/Concepts.hh>

#include "SceneResources.hh"
#include "files/SceneField.hh"

namespace sl::details {

class SceneResourceFields : public kc::StaticClass {
   public:
    static SceneResourceDescriptions read(const SceneField& field);
    static SceneObject write(const SceneResourceDescriptions& descriptions);
};

}  // namespace sl::details
