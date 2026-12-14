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
    if (argc == 1) {
        return DemoRunner::run<ModelImportDemo>();
    }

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

    std::cerr << "Usage: starlight-sandbox "
                 "[material|point-light|orbiting-lights|shadow]\n";
    return 1;
}
