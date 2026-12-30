from conan import ConanFile
from conan.errors import ConanInvalidConfiguration
from conan.tools.cmake import CMakeToolchain, cmake_layout


class StarlightConan(ConanFile):
    settings = "os", "compiler", "build_type", "arch"
    generators = "CMakeDeps"
    options = {"editor": [True, False], "examples": [True, False]}

    default_options = {
        "editor": True,
        "examples": True,
        "*:fPIC": True,
        "*:shared": False,
    }

    def requirements(self):
        self.requires("fmt/10.2.1")
        self.requires("spdlog/1.14.1")
        self.requires("stduuid/1.2.3")
        self.requires("stb/cci.20240531")
        self.requires("mikktspace/cci.20200325")
        self.requires("fastgltf/1.0.1")
        self.requires("sdl/3.4.14")
        self.requires("glm/1.0.3")
        self.requires("nlohmann_json/3.12.0")
        self.requires("yaml-cpp/0.8.0")
        self.requires("p-ranav-glob/0.0.1")

        if self.options.editor:
            self.requires("qt/6.12.1")
            self.requires("qt-advanced-docking-system/5.1.1")

        if self.settings.os == "Macos":
            self.requires("metal-cpp/26")
        elif self.settings.os == "Linux":
            self.requires("vulkan-headers/1.4.350.0")
            self.requires("vulkan-loader/1.4.350.0")
            if self.options.editor:
                # Qt and SDL pin different versions of the XKB library.
                self.requires("xkbcommon/1.6.0", override=True)

    def build_requirements(self):
        self.test_requires("gtest/1.15.0")

    def validate(self):
        if self.settings.os not in ("Macos", "Linux"):
            raise ConanInvalidConfiguration(
                "Starlight currently supports only macOS and Linux."
            )

    def layout(self):
        cmake_layout(self)

    def generate(self):
        toolchain = CMakeToolchain(self)
        toolchain.cache_variables["SL_BUILD_EDITOR"] = bool(self.options.editor)
        toolchain.cache_variables["SL_BUILD_EXAMPLES"] = bool(self.options.examples)
        if self.options.editor:
            toolchain.cache_variables["Qt6_DIR"] = self.generators_folder
            qt_package = self.dependencies.host["qt"]
            toolchain.cache_variables["SL_QT_ROOT"] = qt_package.package_folder
        toolchain.generate()
