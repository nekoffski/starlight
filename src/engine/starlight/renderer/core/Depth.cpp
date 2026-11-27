#include "Depth.hh"

namespace sl {

Result<void> DepthState::validate(Opt<DepthFormat> attachmentFormat) const {
    const bool validFormat =
        not attachmentFormat || *attachmentFormat == DepthFormat::depth32float;
    const bool validComparison =
        compare >= DepthCompare::never && compare <= DepthCompare::always;
    if (not validFormat || not validComparison) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unsupported depth state"
        );
    }
    const bool usesDepth = compare != DepthCompare::always || writeEnabled;
    if (usesDepth && not attachmentFormat) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Depth testing or writes require a depth attachment"
        );
    }
    return {};
}

}  // namespace sl
