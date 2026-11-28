#pragma once

#include <kcore/Concepts.hh>
#include <kcore/Functional.hh>

#include "RenderPass.hh"
#include "starlight/core/Core.hh"
#include "starlight/core/Error.hh"
#include "starlight/renderer/core/RenderResource.hh"

namespace sl {

class RenderPassRecorder : public kc::NonCopyable, public kc::NonMovable {
   public:
    virtual ~RenderPassRecorder() = default;

    // Record synchronously. The encoder and pass inputs are call-scoped.
    virtual Result<void> renderPass(
        const RenderPassDescription& description,
        const RenderPassCallback& record
    ) = 0;
};

}  // namespace sl
