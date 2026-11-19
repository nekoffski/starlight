#include "Depth.hh"

namespace sl {

Result<void> DepthState::validateAttachment(
    Opt<DepthFormat> attachmentFormat
) const {
    if (format != attachmentFormat) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Pipeline depth format does not match pass attachment"
        );
    }
    const bool validFormat = not format || *format == DepthFormat::depth32float;
    const bool validComparison =
        compare >= DepthCompare::never && compare <= DepthCompare::always;
    if (not validFormat || not validComparison) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unsupported depth state"
        );
    }
    const bool usesDepth = compare != DepthCompare::always || writeEnabled;
    if (usesDepth && not format) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Depth testing or writes require a depth attachment"
        );
    }
    return {};
}

}  // namespace sl
