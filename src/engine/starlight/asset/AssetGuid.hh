#pragma once

#include <functional>
#include <kcore/io/FileSystem.hh>

#include "starlight/core/Error.hh"

namespace sl {
class AssetGuid {
   public:
    static Result<AssetGuid> parse(const Str& text);
    const Str& text() const { return m_text; }
    auto operator<=>(const AssetGuid&) const = default;

   private:
    explicit AssetGuid(Str text) : m_text(std::move(text)) {}
    Str m_text;
};

enum class AssetKind { model, panorama };

// Resolve on the engine thread. Return a complete source path for this load.
using AssetLookup =
    std::function<Result<kc::Path>(const AssetGuid&, AssetKind expected)>;
}  // namespace sl
