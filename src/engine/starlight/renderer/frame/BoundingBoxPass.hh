#pragma once

#include <kcore/Concepts.hh>

#include "RenderPath.hh"
#include "RenderRequest.hh"
#include "starlight/core/Error.hh"

namespace sl {

class BoundingBoxPass : public kc::StaticClass {
   public:
    static Result<void> append(
        FramePlan& frame, const RenderView& view, FrameDepthId sceneDepth,
        const BoundingBoxDraws& boxDraws
    );
};

}  // namespace sl
