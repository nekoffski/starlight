#pragma once

#include <kcore/io/FileSystem.hh>

#include "SceneValue.hh"
#include "SceneWriteMode.hh"
#include "starlight/core/Error.hh"

namespace sl::details {

struct SceneFileFormat {
    static Result<SceneFileFormat> forPath(const kc::Path& path);

    Result<SceneValue> read(const kc::Path& path) const;
    Result<void> write(
        const kc::Path& path, const SceneValue& value, SceneWriteMode mode
    ) const;

    Str extension;
    Result<SceneValue> (*decode)(const Str&);
    Result<Str> (*encode)(const SceneValue&);
};

}  // namespace sl::details
