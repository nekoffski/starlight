#pragma once

#include <kcore/Concepts.hh>

#include "GltfFileReader.hh"

namespace sl {
class GltfDocument : public kc::StaticClass {
   public:
    static constexpr u64 maxNodes = 16384;
    static Result<fastgltf::Asset> parse(const GltfFileBytes& bytes, bool json);
};
}  // namespace sl
