#pragma once

#include <kcore/Concepts.hh>
#include <kcore/io/FileSystem.hh>
#include <map>

#include "starlight/core/Error.hh"

namespace sl {
class GltfFiles : public kc::StaticClass {
   public:
    // Source-relative names and binary contents, including the document itself.
    using Files = std::map<Str, Str>;
    static Result<Files> collect(const kc::Path& path);
};
}  // namespace sl
