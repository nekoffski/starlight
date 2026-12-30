#pragma once

#include <kcore/io/FileSystem.hh>

#include "Core.hh"
#include "starlight/core/Core.hh"

namespace sl {

struct Config {
    struct Log {
        log::Level level{log::Level::trace};
    };

    struct Paths {
        kc::Path cwd{kc::Path::cwd()};
        kc::Path assets{kc::Path::join(cwd, "assets")};
    };

    struct Renderer {
        u16 maxFramesInFlight{3u};
        u16 maxTextures{64u};
        u16 maxDirectionalLights{8u};
        u16 maxPointLights{64u};
        u16 maxDirectionalShadowLights{2u};
        u16 maxPointShadowLights{4u};
        u16 maxRectLights{8u};
    };

    Log log;
    Renderer renderer;
    Paths paths;
};

}  // namespace sl
