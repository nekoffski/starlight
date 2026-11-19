#pragma once

#include "starlight/core/Error.hh"

namespace sl {

enum class DepthFormat { depth32float };
enum class DepthCompare {
    never,
    less,
    equal,
    lessEqual,
    greater,
    notEqual,
    greaterEqual,
    always
};

struct DepthState {
    Opt<DepthFormat> format;
    DepthCompare compare{DepthCompare::always};
    bool writeEnabled{false};

    Result<void> validateAttachment(Opt<DepthFormat> attachmentFormat) const;

    bool operator==(const DepthState&) const = default;
};

}  // namespace sl
