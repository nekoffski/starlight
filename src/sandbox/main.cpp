#include <iostream>
#include <string_view>

#include "DemoRunner.hh"
#include "demo/MaterialDemo.hh"
#include "demo/ModelImportDemo.hh"
#include "demo/OrbitingLightsDemo.hh"
#include "demo/PointLightDemo.hh"
#include "demo/ShadowDemo.hh"

int main(int argc, char** argv) {
    using namespace sl::sandbox;

    if (argc == 2) {
        const std::string_view demo{argv[1]};
        if (demo == "material") {
            return DemoRunner::run<MaterialDemo>();
        }
        if (demo == "orbiting-lights") {
            return DemoRunner::run<OrbitingLightsDemo>();
        }
        if (demo == "point-light") {
            return DemoRunner::run<PointLightDemo>();
        }
        if (demo == "shadow") {
            return DemoRunner::run<ShadowDemo>();
        }
    }

    sl::Opt<kc::Path> input;
    sl::Opt<kc::Path> output;
    bool valid = argc % 2 == 1;
    for (int i = 1; valid && i < argc; i += 2) {
        const std::string_view flag{argv[i]};
        const std::string_view path{argv[i + 1]};
        if (path.empty() || path.starts_with("--")) {
            valid = false;
        } else if (flag == "--load" && not input) {
            input.emplace(path);
        } else if (flag == "--save" && not output) {
            output.emplace(path);
        } else {
            valid = false;
        }
    }
    if (valid) {
        return ModelImportDemo::run(
            input.value_or(kc::Path{"assets/scenes/model-import.scene"}), output
        );
    }
    std::cerr << "Usage: starlight-sandbox [--load PATH] [--save PATH]\n"
                 "       starlight-sandbox "
                 "material|point-light|orbiting-lights|shadow\n";
    return 1;
}
