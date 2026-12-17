#pragma once

#include <fastgltf/types.hpp>
#include <kcore/io/FileSystem.hh>

#include "starlight/core/Error.hh"

namespace sl {

using GltfFileBytes = fastgltf::static_vector<std::byte>;

class GltfFileReader {
   public:
    explicit GltfFileReader(const kc::Path& document) : m_document(document) {}

    bool isJson() const { return m_document.endsWith(".gltf"); }
    Result<GltfFileBytes> readDocument();
    Result<kc::Path> sidecarPath(fastgltf::URIView uri) const;
    Result<GltfFileBytes> readSidecar(
        fastgltf::URIView uri, u64 minimumSize = 1
    );

   private:
    Result<GltfFileBytes> read(const kc::Path& path, u64 minimumSize);

    static constexpr u64 maxSourceBytes = 64 * 1024 * 1024;
    kc::Path m_document;
    u64 m_remainingBytes{maxSourceBytes};
};

}  // namespace sl
