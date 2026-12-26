#pragma once

#include <kcore/Concepts.hh>

#include "starlight/core/Error.hh"
#include "starlight/math/Segment3f.hh"

namespace sl::editor {

class SceneSession;

class ViewportPicker : public kc::StaticClass {
   public:
    // Commit one selection after a complete query. A miss clears selection.
    static Result<void> selectAt(
        SceneSession& session, const Segment3f& segment
    );
};

}  // namespace sl::editor
