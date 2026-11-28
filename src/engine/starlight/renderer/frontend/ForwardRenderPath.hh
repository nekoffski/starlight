#pragma once

#include "RenderPath.hh"

namespace sl {

class ForwardRenderPath final : public RenderPath {
   public:
    Result<PreparedFrame> prepare(RenderRequest request) const override;
};

}  // namespace sl
