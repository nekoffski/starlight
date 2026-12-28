#include <iostream>
#include <string_view>

#include "ModelImportDemo.hh"

int main(int argc, char** argv) {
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
        return sl::sandbox::ModelImportDemo::run(
            input.value_or(kc::Path{"assets/scenes/model-import.scene"}), output
        );
    }
    std::cerr
        << "Usage: starlight-demo-model-import [--load PATH] [--save PATH]\n";
    return 1;
}
