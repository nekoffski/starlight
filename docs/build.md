# Build and test

Install Make, Python 3, Conan 2, and CMake 3.25 or newer. Use GCC 14+, Clang 18+, or Apple Clang 17+ (Xcode 16.3+).

From the repository root, initialize the `kcore` submodule, select a compiler, and build and test in Debug.

```sh
git submodule update --init external/kcore
make bootstrap
make test
```

Use `make build-debug` to build without running tests, or `make build-release` for a Release build. Use `make build-editor` to build the optional Qt editor.

## Run the sandbox on macOS

Install the Xcode Metal Toolchain and make sure `slangc` is on your `PATH`. After a Debug build, compile the shaders and launch the sandbox from the repository root.

```sh
bash bin/compile_shaders.sh assets/shaders
./build/Debug/src/sandbox/starlight-sandbox
```
