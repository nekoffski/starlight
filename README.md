# Building Starlight

Install Python 3, Conan 2, and CMake 3.25 or newer. The C++ compiler must be
GCC 14+, Clang 18+, or Apple Clang 17+ (Xcode 16.3+).

Initialize or refresh the shared [kcore](https://github.com/nekoffski/kcore)
submodule from `main` before building:

```sh
git submodule update --init --remote external/kcore
```

CMake builds `kcore::kcore` with Starlight. Conan provides its dependencies,
including YAML and glob support. Validate changes against kcore `main` in both
Starlight and Anchor, then record the tested submodule revision.

On a new machine, select a compiler once:

```sh
make bootstrap
# Or, when the default c++ is too old:
CXX=g++-14 make bootstrap
```

Bootstrap checks compiler versions and writes an ignored Conan profile at
`.starlight/bootstrap.profile`. It does not install dependencies or build the
project. The compiler choice stays in that profile, so subsequent builds need
no `CC` or `CXX` argument:

```sh
make build-debug
# or
make build-release
```

The build target installs Conan dependencies and generates the CMake preset.
On macOS, it selects the `macosx` SDK for Conan unless `SDKROOT` is already set.
When switching compilers, run `make clean`, then bootstrap again with the new
compiler. `make clean` also removes the saved compiler profile, so bootstrap again
after cleaning.

Run `make test` to build Debug and run the GoogleTest suite through CTest.
Run `make fmt-check` to check tracked C++ files with `.clang-format`.

Debug tests include kcore's suite by default. Set `KCORE_BUILD_TESTS=OFF` when
configuring CMake to exclude it. Profiling uses kcore's option:

```sh
cmake --preset conan-debug -DKCORE_ENABLE_PROFILING=ON
```

See the [Starlight documentation](docs/README.md) for the engine architecture.

## Editor

Run `make build-editor` after bootstrapping. Conan installs the editor's
dependencies, including Qt Widgets.

## Sandbox shaders

Before running the sandbox from the repository root, compile its shader assets:

```sh
bash bin/compile_shaders.sh assets/shaders
./build/Debug/src/sandbox/starlight-sandbox
```

This step needs `slangc` in `PATH` and, on macOS, the Xcode Metal Toolchain.
If `xcrun metal --version` reports a missing toolchain, install it using
`xcodebuild -downloadComponent MetalToolchain`. If lookup remains stale after
installation, run `xcrun --kill-cache` and retry `xcrun metal --version`.
Shader outputs are ignored and must be regenerated when sources change. The
sandbox loads an original Blender trail marker and shares its meshes between
a reference marker and a movable lantern. The lantern has a warm emissive lens
and a point light that illuminates nearby geometry. Bloom and the HDR skybox
start enabled. Use WASD to orbit the camera and Q/E to zoom.

- **B** toggles the halo at the same HDR exposure.
- **K** toggles between the HDR skybox and the clear background at the same
  camera pose and exposure.
- **Space** moves the lantern, lens, and point light to the other side.
- **L** detaches or reattaches the point light. The lens stays emissive.
- **Backspace** deletes the lantern entity. Later lantern controls report that
  the selection has expired. The reference marker stays visible.

The Vulkan backend is a stub.

The lantern and material demos use the 1K
[Industrial Sunset (Pure Sky) panorama](https://polyhaven.com/a/industrial_sunset_puresky)
by Sergej Majboroda, with the sky-only edit by Jarod Guest. The
[bundled HDRI](assets/skyboxes/industrial_sunset_puresky_1k.hdr) uses the
[Poly Haven CC0 license](https://polyhaven.com/license).

The [model import demo](src/sandbox/demo/ModelImportDemo.cpp) opens the GLB by
default. To use the separate export, change `modelPath` to
`models/trail_marker/trail_marker.gltf` and rebuild. Both exports are included
in the repository under the [MIT license](LICENSE). To regenerate them with
Blender 4.5 LTS, run:

```sh
blender --background --factory-startup --python assets/models/trail_marker/export.py
```

Run the material comparison with
`./build/Debug/src/sandbox/starlight-sandbox material`. It uses the same HDR
skybox in both output modes. The ramp above the spheres goes from black to
four times SDR white. The right side clips in direct rendering and retains a
gradient with tone mapping.

- **H** switches between HDR tone mapping and direct rendering with the same
  scene and camera.
- **[ / ]** halve or double HDR exposure, from 1/16× to 16×.
- **I** toggles diffuse environment lighting at the same camera pose, skybox,
  and exposure.
- **WASD / Q/E** orbit and zoom. **Esc** closes the demo.

The `point-light` and `shadow` arguments select the other demos. In
`ShadowDemo`, left-click pauses or resumes the cube.

Each demo takes an `Application&` and a `WindowId` at construction and provides
`update(window, deltaTime)` and `draw(app, renderWindow)`.
[`DemoRunner`](src/sandbox/DemoRunner.hh) handles startup, common window events,
frame timing, and pacing.
