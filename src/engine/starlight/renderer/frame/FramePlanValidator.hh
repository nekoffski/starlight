#pragma once

#include "RenderPath.hh"

namespace sl {

class PrimitivePool;
class RenderDevice;

class FramePlanValidator {
   public:
    FramePlanValidator(
        RenderDevice& device, PrimitivePool& primitives, u32 maxTextures
    );

    /// Checks the plan's declarations and live dependencies before queueing.
    Result<void> validate(const FramePlan& frame) const;

   private:
    Result<void> validatePass(
        const PassPlan& pass, u64 itemCount, Opt<DepthFormat> depthFormat
    ) const;
    /// Returns the validated item's shader for parameter checks in its passes.
    Result<const ShaderDescription*> validateItem(
        const RenderItem& item, const ShaderResourceDependencies& frameResources
    ) const;
    Result<void> validateSampledResourceBindings(
        const RenderItem& item, const ShaderDescription& shader
    ) const;
    Result<void> validateDrawParameters(
        const ShaderDescription& shader, const RenderItem& item,
        const PassPlan& pass
    ) const;
    Result<void> validatePrimitive(
        const ShaderDescription& shader, const PrimitiveDraw& draw
    ) const;

    const RenderDevice& m_device;
    const PrimitivePool& m_primitivePool;
    u32 m_maxTextures;
};

}  // namespace sl
