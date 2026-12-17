#include "AssetGuid.hh"

namespace sl {
Result<AssetGuid> AssetGuid::parse(const Str& text) {
    constexpr size_t digits = 32;
    if (text.size() != digits ||
        text.find_first_not_of("0123456789abcdef") != Str::npos ||
        text.find_first_not_of('0') == Str::npos) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid asset GUID '{}'", text
        );
    }
    return AssetGuid{text};
}

}  // namespace sl
