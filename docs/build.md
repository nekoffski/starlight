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

## Incremental and focused checks

Reuse the configured Debug build when its dependencies and component switches are current. Build the target that owns the changed behavior and select its tests by name.

```sh
cmake --build --preset conan-debug --target starlight-scene-tests
ctest --preset conan-debug --output-on-failure --no-tests=error -R '^(Scene|SceneFiles|JsonSceneFile|EcsRegistry)\.'
```

The editor's GoogleTest suites run together in one CTest entry. Use `make test-editor` to build the editor test target incrementally and run its offscreen tests. Pass a GoogleTest filter to select a suite or case inside that entry.

```sh
make test-editor FILTER='SceneFileActionsTest.*'
```

On macOS, use `make test-editor-native` when checking scene file dialogs or changes to native editor interaction. It runs the scene-picker regression and scene save, open, and restoration test with the Cocoa platform and the production dialog defaults. Select other native-compatible cases with `SL_EDITOR_TEST_NATIVE=1 make test-editor FILTER='<filter>'`. The smoke check needs native window and Metal access and uses temporary projects and isolated settings. The editor CTest entry has a timeout to catch hung dialogs.

For GPU readbacks and native editor tests, use a local execution environment with the required device and window server access. Inspect output for skipped tests before reporting verification. The aggregate editor test's individual GoogleTest results are in `build/Debug/Testing/Temporary/LastTest.log` after a CTest run.

Use `make fmt-check` to check existing tracked and non-ignored untracked C++ and Objective-C++ sources. Use `clang-format --dry-run --Werror` with explicit filenames during focused edits.

## Run the sandbox on macOS

Install the Xcode Metal Toolchain and make sure `slangc` is on your `PATH`. After a Debug build, compile the shaders and launch the sandbox from the repository root.

```sh
bash bin/compile_shaders.sh assets/shaders
./build/Debug/src/sandbox/starlight-sandbox
```

## Run the editor

Open the Debug editor bundle on macOS with `open build/Debug/src/editor/starlight-editor.app`. On Linux, run `./build/Debug/src/editor/starlight-editor`.

For interactive testing on macOS, the editor bundle uses the identifier `com.nekoffski.starlight.editor.dev`. Approve that application in Codex Computer Use settings to inspect and operate the rebuilt editor. Use a disposable project under `agent-out/` for testing user workflows. Check changed behavior through the normal editor controls and observe the resulting state. Use focused automated tests for repeatable assertions.
