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
        const PassPlan& pass, Opt<DepthFormat> depthFormat
    ) const;
    /// Returns the validated group's shader for parameter checks in its passes.
    Result<const ShaderDescription*> validateGroup(
        const DrawGroup& group, const ShaderResourceDependencies& frameResources
    ) const;
    Result<void> validateSampledResourceBindings(
        const DrawGroup& group, const ShaderDescription& shader
    ) const;
    Result<void> validateDrawParameters(
        const ShaderDescription& shader, const DrawGroup& group,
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
