# Build and test

Install Make, Python 3, Conan 2, and CMake 3.25 or newer. Use GCC 14+, Clang 18+, or Apple Clang 17+ (Xcode 16.3+).

From the repository root, initialize the `kcore` submodule, select a compiler, and build and test in Debug.

```sh
git submodule update --init external/kcore
make bootstrap
make test
```

Use `make build-debug` for Debug and `make build` or `make build-release` for Release. Both build the engine, sandbox, and Qt editor by default. `make test` builds Debug and runs CTest.

Select the applications with `EDITOR` and `SANDBOX`. These switches work with either build configuration and with `make test`.

```sh
make build-debug EDITOR=False
make build SANDBOX=False
make test EDITOR=False SANDBOX=False
```

The engine-only configuration builds and tests the engine without Qt or either application.

## Run the sandbox on macOS

Install the Xcode Metal Toolchain and make sure `slangc` is on your `PATH`. After a Debug build, compile the shaders and launch the sandbox from the repository root.

```sh
bash bin/compile_shaders.sh assets/shaders
./build/Debug/src/sandbox/starlight-sandbox
```

## Run the editor

Open the Debug editor bundle on macOS with `open build/Debug/src/editor/starlight-editor.app`. On Linux, run `./build/Debug/src/editor/starlight-editor`.
