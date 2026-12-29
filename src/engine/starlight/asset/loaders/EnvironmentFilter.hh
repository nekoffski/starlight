#pragma once

namespace sl {

// Specular keeps the sharp sky at level zero and adds GGX-filtered
// levels spaced uniformly in perceptual roughness through 1.
enum class EnvironmentFilter { none, specular };

}  // namespace sl
